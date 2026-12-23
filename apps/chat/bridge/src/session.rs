//! The WhatsApp side: one linked account, the events it sends and the things the app asks for.
//!
//! Events and answers use plain identifiers. People and groups are written the way WhatsApp
//! writes them ("4915100000000@s.whatsapp.net", "…@g.us"). WhatsApp also gives people a hidden
//! id ("…@lid"); wherever the phone number behind one is known, the number is used, so a person
//! is one chat and not two.

use crate::content;
use crate::outbox::Outbox;
use anyhow::{Context, anyhow, bail};
use serde_json::{Map, Value, json};
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::Duration;
use tokio::sync::{Mutex as AsyncMutex, mpsc};
use whatsapp_rust::bot::BotHandle;
use whatsapp_rust::download::{DownloadLimits, Downloadable, MediaType};
use whatsapp_rust::features::PresencePolicy;
use whatsapp_rust::prelude::*;
use whatsapp_rust::pair_code::PairCodeOptions;
use whatsapp_rust::protobuf::{Enumeration, MessageField};
use whatsapp_rust::types::events::{Event, EventHandler, EventInterest};
use whatsapp_rust::types::message::MessageSource;
use whatsapp_rust::types::presence::{ChatActivity, PresenceStatus, ReceiptType};
use whatsapp_rust::wacore::iq::contacts::ProfilePictureLookup;
use whatsapp_rust::wacore::stanza::groups::GroupNotificationAction;
use whatsapp_rust::wacore::store::DevicePropsOverride;
use whatsapp_rust::wacore_binary::JidExt;
use whatsapp_rust::waproto::whatsapp as wa;
use whatsapp_rust::{
    Client, EditOptions, Jid, MessageId, MessageRef, ProfilePictureRequest, ProfilePictureTarget, ProfilePictureType, SendOptions,
    SendRequest, UploadOptions,
};

/// Attachments above this are refused in both directions (WhatsApp's own photo and video limit
/// is far lower; documents may be larger than this helper is willing to hold in memory).
const MAX_FILE: u64 = 100 * 1024 * 1024;

const REVOKE: i32 = 0;
const MESSAGE_EDIT: i32 = 14;

struct Running {
    client: Arc<Client>,
    handle: BotHandle,
    events: tokio::task::JoinHandle<()>,
}

pub struct Session {
    dir: PathBuf,
    outbox: Arc<Outbox>,
    running: AsyncMutex<Option<Running>>,
    people: Mutex<People>,
}

#[derive(Default)]
struct People {
    /// Hidden id to phone number, both without the server part.
    numbers: HashMap<String, String>,
    /// Hidden ids already handed to the app because no number was known yet.
    unnamed: HashSet<String>,
    /// Who has read each of our group messages, and how many people each group has.
    readers: HashMap<String, HashSet<String>>,
    sizes: HashMap<String, usize>,
}

/// Passes events on in the order they happened; the library calls this inline.
struct Tap(mpsc::UnboundedSender<Arc<Event>>);

impl EventHandler for Tap {
    fn handle_event(&self, event: Arc<Event>) {
        let _ = self.0.send(event);
    }
    fn interest(&self) -> EventInterest {
        EventInterest::ALL
    }
}

impl Session {
    pub fn new(dir: PathBuf, outbox: Arc<Outbox>) -> Self {
        Self { dir, outbox, running: AsyncMutex::new(None), people: Mutex::default() }
    }

    fn store(&self) -> PathBuf {
        self.dir.join("whatsapp.sqlite3")
    }

    fn linked_mark(&self) -> PathBuf {
        self.dir.join("linked")
    }

    /// Reconnects an account that is already linked. Without one, nothing is contacted.
    pub async fn resume(self: &Arc<Self>) {
        if !self.linked_mark().exists() {
            self.status("unlinked", "");
        } else if let Err(error) = self.start(None).await {
            self.status("failed", &error.to_string());
        }
    }

    pub async fn stop(&self) {
        if let Some(running) = self.running.lock().await.take() {
            let _ = tokio::time::timeout(Duration::from_secs(4), running.handle.shutdown()).await;
            running.events.abort();
        }
    }

    fn status(&self, state: &str, detail: &str) {
        self.outbox.pass(json!({"e": "status", "state": state, "detail": detail}));
    }

    async fn client(&self) -> anyhow::Result<Arc<Client>> {
        let running = self.running.lock().await;
        running.as_ref().map(|running| running.client.clone()).ok_or_else(|| anyhow!("No WhatsApp account is linked"))
    }

    /// Connects. With a phone number, WhatsApp answers with a code to type on the phone; without
    /// one, with QR codes to scan.
    async fn start(self: &Arc<Self>, phone: Option<String>) -> anyhow::Result<()> {
        self.stop().await;
        self.status("connecting", "");
        let store = SqliteStore::open(&self.store().to_string_lossy()).await.context("Could not open the account file")?;
        for suffix in ["", "-wal", "-shm"] {
            let path = PathBuf::from(format!("{}{suffix}", self.store().display()));
            if path.exists() {
                crate::private(&path)?;
            }
        }
        let (tap, mut events) = mpsc::unbounded_channel();
        // The app says when the user is really here, so the phone keeps its notifications.
        let mut builder = Bot::builder()
            .with_backend(store)
            .with_presence_policy(PresencePolicy::Manual)
            .with_device_props(
                DevicePropsOverride::new()
                    .with_os("Kestrel Chat (unofficial)")
                    .with_platform_type(wa::device_props::PlatformType::DESKTOP),
            )
            .with_event_handler(Tap(tap));
        if let Some(phone_number) = phone {
            builder = builder.with_pair_code(PairCodeOptions { phone_number, ..Default::default() });
        }
        let bot = builder.build().await.context("Could not start WhatsApp")?;
        let client = bot.client();
        let handle = bot.spawn();
        let session = self.clone();
        let reader = client.clone();
        let events = tokio::spawn(async move {
            while let Some(event) = events.recv().await {
                session.event(&reader, &event).await;
            }
        });
        *self.running.lock().await = Some(Running { client, handle, events });
        Ok(())
    }

    /// Signs this computer out of the account and deletes every key it held.
    async fn unlink(self: &Arc<Self>) -> anyhow::Result<()> {
        if let Some(running) = self.running.lock().await.take() {
            let _ = tokio::time::timeout(Duration::from_secs(10), running.client.logout()).await;
            let _ = tokio::time::timeout(Duration::from_secs(4), running.handle.shutdown()).await;
            running.events.abort();
        }
        self.forget();
        self.status("unlinked", "");
        Ok(())
    }

    fn forget(&self) {
        let _ = std::fs::remove_file(self.linked_mark());
        for suffix in ["", "-wal", "-shm"] {
            let _ = std::fs::remove_file(format!("{}{suffix}", self.store().display()));
        }
        if std::fs::remove_dir_all(self.dir.join("media")).is_ok() {
            let _ = std::fs::create_dir_all(self.dir.join("media"));
        }
        self.drop_codes();
        *self.people.lock().unwrap() = People::default();
        self.outbox.clear();
    }

    /// Deletes the pictures of codes that are used or no longer wanted.
    fn drop_codes(&self) {
        for old in std::fs::read_dir(&self.dir).into_iter().flatten().flatten() {
            if old.file_name().to_string_lossy().starts_with("qr-") {
                let _ = std::fs::remove_file(old.path());
            }
        }
    }

    // ---- who is who ----

    fn learn(&self, lid: &str, pn: &str) {
        let (lid, pn) = (user(lid), user(pn));
        if lid.is_empty() || pn.is_empty() {
            return;
        }
        let mut people = self.people.lock().unwrap();
        let was_unnamed = people.unnamed.remove(lid);
        people.numbers.insert(lid.to_owned(), pn.to_owned());
        drop(people);
        if was_unnamed {
            self.outbox.push(json!({"e": "same", "from": format!("{lid}@lid"), "to": format!("{pn}@s.whatsapp.net")}));
        }
    }

    async fn name_of(&self, client: &Client, jid: &Jid) -> String {
        if !jid.is_lid() {
            return jid.to_non_ad_string();
        }
        let lid = jid.user.to_string();
        if let Some(pn) = self.people.lock().unwrap().numbers.get(&lid) {
            return format!("{pn}@s.whatsapp.net");
        }
        if let Ok(Some(entry)) = client.get_lid_pn_entry(&jid.to_non_ad()).await {
            let pn = entry.phone_number.to_string();
            self.learn(&lid, &pn);
            return format!("{pn}@s.whatsapp.net");
        }
        self.people.lock().unwrap().unnamed.insert(lid.clone());
        format!("{lid}@lid")
    }

    async fn name_text(&self, client: &Client, id: &str) -> String {
        match id.parse::<Jid>() {
            Ok(jid) => self.name_of(client, &jid).await,
            Err(_) => id.to_owned(),
        }
    }

    fn learn_source(&self, source: &MessageSource) {
        let pair = |a: &Jid, b: &Option<Jid>| {
            let Some(b) = b else { return };
            if a.is_lid() && b.is_pn() {
                self.learn(&a.user, &b.user);
            } else if a.is_pn() && b.is_lid() {
                self.learn(&b.user, &a.user);
            }
        };
        pair(&source.sender, &source.sender_alt);
        if !source.is_group {
            pair(&source.chat, if source.is_from_me { &source.recipient_alt } else { &source.sender_alt });
        }
    }

    // ---- what happens ----

    async fn event(self: &Arc<Self>, client: &Arc<Client>, event: &Event) {
        match event {
            Event::PairingQrCode(qr) => match self.draw(&qr.code) {
                Ok(path) => self.outbox.pass(json!({"e": "qr", "path": path, "secs": qr.timeout.as_secs()})),
                Err(error) => self.status("failed", &error.to_string()),
            },
            Event::PairingCode(code) => {
                self.outbox.pass(json!({"e": "code", "code": code.code, "secs": code.timeout.as_secs()}));
            }
            Event::PairingCodeError(_) => self.status("failed", "WhatsApp did not accept that number. Check it, wait a minute and try again."),
            Event::PairingQrCodesExhausted(_) => self.status("expired", ""),
            Event::PairError(_) => self.status("failed", "WhatsApp could not link this computer. Try again."),
            Event::PairSuccess(pair) => {
                let _ = std::fs::write(self.linked_mark(), "");
                self.drop_codes();
                self.learn(&pair.lid.user, &pair.id.user);
                self.status("syncing", "");
            }
            Event::Connected(_) => {
                let _ = std::fs::write(self.linked_mark(), "");
                if let Some(me) = client.pn() {
                    if let Some(lid) = client.lid() {
                        self.learn(&lid.user, &me.user);
                    }
                    self.outbox.push(json!({"e": "me", "id": me.to_non_ad_string(), "name": client.push_name()}));
                }
                self.status("online", "");
                let (session, client) = (self.clone(), client.clone());
                tokio::spawn(async move { session.groups(&client).await });
            }
            Event::SelfPushNameUpdated(name) => {
                if let Some(me) = client.pn() {
                    self.outbox.push(json!({"e": "me", "id": me.to_non_ad_string(), "name": name.new_name}));
                }
            }
            Event::Disconnected(_) => self.status("offline", ""),
            Event::LoggedOut(_) => {
                // The phone removed this computer, so the keys are dead. The app keeps its chats
                // until the user says otherwise.
                let _ = std::fs::remove_file(self.linked_mark());
                for suffix in ["", "-wal", "-shm"] {
                    let _ = std::fs::remove_file(format!("{}{suffix}", self.store().display()));
                }
                self.status("loggedout", "");
            }
            Event::TemporaryBan(ban) => {
                let hours = ban.expire.as_secs().div_ceil(3600);
                self.status("banned", &hours.to_string());
            }
            Event::ClientOutdated(_) => self.status("outdated", ""),
            Event::StreamReplaced(_) => self.status("replaced", ""),
            Event::HistorySync(history) => self.history(client, history).await,
            Event::Messages(batch) => {
                for message in batch.messages.iter() {
                    self.message(client, message).await;
                }
            }
            Event::UndecryptableMessage(lost) if !lost.info.source.is_from_me => {
                let source = &lost.info.source;
                if skipped(&source.chat) {
                    return;
                }
                self.learn_source(source);
                let mut out = Map::new();
                out.insert("kind".into(), json!("waiting"));
                self.emit_message(client, out, source, &lost.info.id, lost.info.timestamp.as_secs(), &lost.info.push_name).await;
            }
            Event::Receipt(receipt) => self.receipt(client, receipt).await,
            Event::ChatPresence(update) => {
                self.learn_source(&update.source);
                let chat = self.name_of(client, &update.source.chat).await;
                let who = self.name_of(client, &update.source.sender).await;
                let doing = match update.state {
                    ChatActivity::Typing => "typing",
                    ChatActivity::RecordingAudio => "recording",
                    _ => "",
                };
                self.outbox.pass(json!({"e": "typing", "chat": chat, "from": who, "doing": doing}));
            }
            Event::Presence(update) => {
                let who = self.name_of(client, &update.from).await;
                let seen = update.last_seen.map_or(0, |at| at.as_secs());
                self.outbox.pass(json!({"e": "presence", "id": who, "online": update.status == PresenceStatus::Available, "seen": seen}));
            }
            Event::ContactUpdate(update) => {
                if let (Some(lid), Some(pn)) = (&update.action.lid_jid, &update.action.pn_jid) {
                    self.learn(lid, pn);
                }
                let id = self.name_of(client, &update.jid).await;
                let name = update.action.full_name.as_deref().or(update.action.first_name.as_deref()).unwrap_or("");
                self.outbox.push(json!({"e": "contact", "id": id, "name": name}));
            }
            Event::PictureUpdate(update) => {
                let id = self.name_of(client, &update.jid).await;
                self.outbox.push(json!({"e": "picture", "id": id}));
            }
            Event::GroupUpdate(update) => {
                let id = update.group_jid.to_non_ad_string();
                self.people.lock().unwrap().sizes.remove(&id);
                if let GroupNotificationAction::Subject { subject, .. } = &*update.action {
                    self.outbox.push(json!({"e": "chat", "id": id, "name": subject}));
                }
            }
            Event::PinUpdate(update) => self.flag(client, &update.jid, "pinned", update.action.pinned == Some(true)).await,
            Event::ArchiveUpdate(update) => self.flag(client, &update.jid, "archived", update.action.archived == Some(true)).await,
            Event::MuteUpdate(update) => self.flag(client, &update.jid, "muted", update.action.muted == Some(true)).await,
            Event::MarkChatAsReadUpdate(update) => self.flag(client, &update.jid, "unread", update.action.read == Some(false)).await,
            Event::StarUpdate(update) => {
                let chat = self.name_of(client, &update.chat_jid).await;
                self.outbox.push(json!({"e": "star", "chat": chat, "id": update.message_id, "on": update.action.starred == Some(true)}));
            }
            Event::DeleteMessageForMeUpdate(update) => {
                let chat = self.name_of(client, &update.chat_jid).await;
                self.outbox.push(json!({"e": "hidden", "chat": chat, "id": update.message_id}));
            }
            _ => {}
        }
    }

    async fn flag(&self, client: &Client, jid: &Jid, name: &str, on: bool) {
        if skipped(jid) {
            return;
        }
        let chat = self.name_of(client, jid).await;
        self.outbox.push(json!({"e": "flag", "chat": chat, "flag": name, "on": on}));
    }

    /// The names of the groups this account is in, which history may leave out.
    async fn groups(&self, client: &Client) {
        let Ok(groups) = client.groups().list_participating().await else { return };
        for group in groups {
            let id = group.id.to_non_ad_string();
            if let Some(count) = group.participant_count {
                self.people.lock().unwrap().sizes.insert(id.clone(), count as usize);
            }
            if let Some(subject) = group.subject {
                self.outbox.push(json!({"e": "chat", "id": id, "name": subject}));
            }
        }
    }

    async fn emit_message(&self, client: &Client, mut out: Map<String, Value>, source: &MessageSource, id: &str, at: i64, push_name: &str) {
        let chat = self.name_of(client, &source.chat).await;
        let from = self.name_of(client, &source.sender).await;
        if let Some(quoted) = out.get("quoteFrom").and_then(Value::as_str).map(str::to_owned) {
            let quoted = self.name_text(client, &quoted).await;
            out.insert("quoteFrom".into(), json!(quoted));
        }
        for (key, value) in [
            ("e", json!("message")),
            ("chat", json!(chat)),
            ("id", json!(id)),
            ("from", json!(from)),
            // The exact sender, needed to answer, react to or mark this message.
            ("key", json!(source.sender.to_non_ad_string())),
            ("push", json!(push_name)),
            ("me", json!(source.is_from_me)),
            ("at", json!(at)),
            ("live", json!(true)),
        ] {
            out.insert(key.to_owned(), value);
        }
        self.outbox.push(Value::Object(out));
    }

    async fn message(&self, client: &Arc<Client>, message: &whatsapp_rust::types::events::InboundMessage) {
        let info = &message.info;
        let source = &info.source;
        if skipped(&source.chat) {
            return;
        }
        self.learn_source(source);
        let base = message.message.get_base_message();
        if let Some(reaction) = base.reaction_message.as_option() {
            if let Some(target) = reaction.key.as_option().and_then(|key| key.id.as_deref()) {
                let chat = self.name_of(client, &source.chat).await;
                let from = self.name_of(client, &source.sender).await;
                self.outbox.push(json!({"e": "reaction", "chat": chat, "id": target, "from": from, "me": source.is_from_me,
                    "push": info.push_name.to_string(), "emoji": reaction.text.as_deref().unwrap_or("")}));
            }
            return;
        }
        if let Some(protocol) = base.protocol_message.as_option() {
            let kind = protocol.r#type.map(|kind| kind.to_i32()).unwrap_or(-1);
            let Some(target) = protocol.key.as_option().and_then(|key| key.id.as_deref()) else { return };
            let chat = self.name_of(client, &source.chat).await;
            if kind == REVOKE {
                self.outbox.push(json!({"e": "revoked", "chat": chat, "id": target}));
            } else if kind == MESSAGE_EDIT
                && let Some(edited) = protocol.edited_message.as_option()
            {
                let edited = edited.get_base_message();
                let text = edited.text_content().or_else(|| edited.get_caption()).unwrap_or("");
                self.outbox.push(json!({"e": "edited", "chat": chat, "id": target, "text": text}));
            }
            return;
        }
        if let Some(fields) = content::fields(&message.message, &info.id, &self.dir.join("media")) {
            self.emit_message(client, fields, source, &info.id, info.timestamp.as_secs(), &info.push_name).await;
        }
    }

    async fn receipt(&self, client: &Arc<Client>, receipt: &whatsapp_rust::types::events::Receipt) {
        self.learn_source(&receipt.source);
        let chat = self.name_of(client, &receipt.source.chat).await;
        let ids: Vec<&str> = receipt.message_ids.iter().map(AsRef::as_ref).collect();
        if matches!(receipt.r#type, ReceiptType::ReadSelf | ReceiptType::PlayedSelf) || (receipt.source.is_from_me && receipt.r#type == ReceiptType::Read) {
            self.outbox.push(json!({"e": "flag", "chat": chat, "flag": "unread", "on": false}));
            return;
        }
        let mut state = match receipt.r#type {
            ReceiptType::Delivered => 2,
            ReceiptType::Read => 3,
            ReceiptType::Played => 4,
            _ => return,
        };
        if receipt.source.is_from_me {
            return;
        }
        let mut done: Vec<String> = ids.iter().map(|id| (*id).to_owned()).collect();
        if receipt.source.chat.is_group() && state >= 3 {
            // A group message counts as read once everyone else has read it.
            let size = self.size(client, &receipt.source.chat, &chat).await;
            let reader = receipt.source.sender.user.to_string();
            let mut people = self.people.lock().unwrap();
            done.retain(|id| {
                let readers = people.readers.entry(id.clone()).or_default();
                readers.insert(reader.clone());
                size > 1 && readers.len() >= size - 1
            });
            if done.is_empty() {
                done = ids.iter().map(|id| (*id).to_owned()).collect();
                state = 2;
            }
        }
        self.outbox.push(json!({"e": "receipt", "chat": chat, "ids": done, "state": state}));
    }

    async fn size(&self, client: &Client, jid: &Jid, id: &str) -> usize {
        if let Some(size) = self.people.lock().unwrap().sizes.get(id) {
            return *size;
        }
        let size = client.groups().fetch_metadata(&jid.to_non_ad()).await.map_or(0, |group| group.participants.len());
        self.people.lock().unwrap().sizes.insert(id.to_owned(), size);
        size
    }

    /// Files one part of the history the phone sends after linking, or when asked for more.
    async fn history(&self, client: &Arc<Client>, lazy: &whatsapp_rust::types::events::LazyHistorySync) {
        let asked = lazy.peer_data_request_session_id().is_some();
        let Some(history) = lazy.get() else { return };
        for pair in &history.phone_number_to_lid_mappings {
            if let (Some(pn), Some(lid)) = (&pair.pn_jid, &pair.lid_jid) {
                self.learn(lid, pn);
            }
        }
        for name in &history.pushnames {
            if let (Some(id), Some(push)) = (&name.id, &name.pushname) {
                let id = self.name_text(client, id).await;
                self.outbox.push(json!({"e": "contact", "id": id, "push": push}));
            }
        }
        for chat in &history.conversations {
            let Ok(jid) = chat.id.parse::<Jid>() else { continue };
            if skipped(&jid) {
                continue;
            }
            if let (Some(lid), Some(pn)) = (&chat.lid_jid, &chat.pn_jid) {
                self.learn(lid, pn);
            }
            let id = self.name_of(client, &jid).await;
            let mut out = json!({"e": "chat", "id": id, "name": chat.name.as_deref().or(chat.display_name.as_deref()).unwrap_or("")});
            if !asked {
                let muted = chat.mute_end_time.unwrap_or(0);
                out["at"] = json!(chat.conversation_timestamp.or(chat.last_msg_timestamp).unwrap_or(0));
                out["unread"] = json!(chat.unread_count.unwrap_or(0).max(u32::from(chat.marked_as_unread == Some(true))));
                out["archived"] = json!(chat.archived == Some(true));
                out["pinned"] = json!(chat.pinned.unwrap_or(0) > 0);
                out["muted"] = json!(muted != 0);
            }
            if asked {
                out["older"] = json!(chat.messages.len());
            }
            self.outbox.push(out);
            for entry in &chat.messages {
                if let Some(message) = entry.message.as_option() {
                    self.old_message(client, &jid, &id, message).await;
                }
            }
        }
        if !asked && let Some(progress) = lazy.progress() {
            self.outbox.pass(json!({"e": "progress", "percent": progress.min(100)}));
        }
    }

    async fn old_message(&self, client: &Client, jid: &Jid, chat: &str, message: &wa::WebMessageInfo) {
        let (Some(body), Some(key)) = (message.message.as_option(), message.key.as_option()) else { return };
        let Some(id) = key.id.as_deref() else { return };
        let Some(mut out) = content::fields(body, id, &self.dir.join("media")) else { return };
        let me = key.from_me == Some(true);
        let sender = message.participant.as_deref().or(key.participant.as_deref());
        let own = client.pn().map(|own| own.to_non_ad_string()).unwrap_or_default();
        let exact = if me { own } else { sender.map_or_else(|| jid.to_non_ad_string(), str::to_owned) };
        let from = self.name_text(client, &exact).await;
        if let Some(quoted) = out.get("quoteFrom").and_then(Value::as_str).map(str::to_owned) {
            let quoted = self.name_text(client, &quoted).await;
            out.insert("quoteFrom".into(), json!(quoted));
        }
        let status = message.status.map_or(0, |status| status.to_i32());
        let mut reactions = Vec::new();
        for reaction in &message.reactions {
            let Some(emoji) = reaction.text.as_deref().filter(|emoji| !emoji.is_empty()) else { continue };
            let Some(key) = reaction.key.as_option() else { continue };
            let mine = key.from_me == Some(true);
            let who = key.participant.as_deref().or(key.remote_jid.as_deref()).unwrap_or("");
            reactions.push(json!({"from": self.name_text(client, who).await, "me": mine, "emoji": emoji}));
        }
        for (name, value) in [
            ("e", json!("message")),
            ("chat", json!(chat)),
            ("id", json!(id)),
            ("from", json!(from)),
            ("key", json!(exact)),
            ("push", json!(message.push_name.as_deref().unwrap_or(""))),
            ("me", json!(me)),
            ("at", json!(message.message_timestamp.unwrap_or(0))),
            ("live", json!(false)),
            // The phone counts from "pending" at 1; the app from "sent" at 1.
            ("state", json!((status - 1).max(1))),
            ("starred", json!(message.starred == Some(true))),
            ("reactions", json!(reactions)),
        ] {
            out.insert(name.to_owned(), value);
        }
        self.outbox.push(Value::Object(out));
    }

    /// Draws a QR code as a picture the app can show. Each one gets its own name, because the app
    /// keeps pictures it has already read.
    fn draw(&self, code: &str) -> anyhow::Result<String> {
        use qrcode::{Color, EcLevel, QrCode};
        let code = QrCode::with_error_correction_level(code, EcLevel::L)?;
        let (side, quiet) = (code.width(), 2);
        let full = side + quiet * 2;
        let scale = (560 / full).max(1) as u32;
        let picture = image::GrayImage::from_fn(full as u32 * scale, full as u32 * scale, |x, y| {
            let (x, y) = ((x / scale) as usize, (y / scale) as usize);
            let inside = x >= quiet && y >= quiet && x < side + quiet && y < side + quiet;
            image::Luma([if inside && code[(x - quiet, y - quiet)] == Color::Dark { 0 } else { 255 }])
        });
        self.drop_codes();
        let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH)?.as_millis();
        let path = self.dir.join(format!("qr-{stamp}.png"));
        picture.save(&path)?;
        crate::private(&path)?;
        Ok(path.to_string_lossy().into_owned())
    }

    // ---- what the app asks for ----

    pub async fn call(self: &Arc<Self>, name: &str, ask: &Value) -> anyhow::Result<Value> {
        let text = |key: &str| ask.get(key).and_then(Value::as_str).unwrap_or("");
        let on = ask.get("on").and_then(Value::as_bool).unwrap_or(false);
        match name {
            "link" => {
                let phone: String = text("phone").chars().filter(char::is_ascii_digit).collect();
                if !text("phone").is_empty() && !(7..=15).contains(&phone.len()) {
                    bail!("Enter the whole number with its country code, such as +49 151 00000000");
                }
                self.start((!phone.is_empty()).then_some(phone)).await?;
                return Ok(json!({}));
            }
            "cancel" => {
                self.stop().await;
                if !self.linked_mark().exists() {
                    self.forget();
                }
                self.status("unlinked", "");
                return Ok(json!({}));
            }
            "unlink" => {
                self.unlink().await?;
                return Ok(json!({}));
            }
            _ => {}
        }

        let client = self.client().await?;
        let chat = || -> anyhow::Result<Jid> { text("chat").parse().map_err(|_| anyhow!("Unknown chat")) };
        match name {
            "send" => {
                let body = text("text");
                if body.trim().is_empty() {
                    bail!("The message is empty");
                }
                let message = match self.quote(ask) {
                    Some(context) => wa::Message::text_with_context(body, context),
                    None => wa::Message::text(body),
                };
                self.deliver(client, chat()?, message, text("id"));
                Ok(json!({}))
            }
            "file" => {
                let (session, ask, to) = (self.clone(), ask.clone(), chat()?);
                tokio::spawn(async move {
                    let id = ask.get("id").and_then(Value::as_str).unwrap_or("").to_owned();
                    let sent = match session.attach(&client, &ask).await {
                        Ok(message) => {
                            let raw = content::encode(&message);
                            session.hand_over(&client, &to, message, &id).await.map(|()| raw)
                        }
                        Err(error) => Err(error),
                    };
                    session.tell_sent(&client, &to, &id, sent).await;
                });
                Ok(json!({}))
            }
            "forward" => {
                let source = if text("raw").is_empty() { wa::Message::text(text("text")) } else { content::decode(text("raw"))? };
                self.deliver(client, chat()?, source.prepare_for_forward(), text("id"));
                Ok(json!({}))
            }
            "react" => {
                let (chat, sender) = (chat()?, text("key").parse::<Jid>().ok());
                let target = target(&chat, sender.as_ref(), ask)?;
                client.send_reaction(&target, text("emoji")).await?;
                Ok(json!({}))
            }
            "edit" => {
                client.edit_message_raw(chat()?, text("id"), wa::Message::text(text("text")), EditOptions::default()).await?;
                Ok(json!({}))
            }
            "revoke" => {
                let (chat, sender) = (chat()?, text("key").parse::<Jid>().ok());
                client.revoke_message(&target(&chat, sender.as_ref(), ask)?).await?;
                Ok(json!({}))
            }
            "star" => {
                let (chat, sender) = (chat()?, text("key").parse::<Jid>().ok());
                let target = target(&chat, sender.as_ref(), ask)?;
                if on { client.chat_actions().star_message(&target).await? } else { client.chat_actions().unstar_message(&target).await? }
                Ok(json!({}))
            }
            "read" => {
                let chat = chat()?;
                if ask.get("tell").and_then(Value::as_bool).unwrap_or(true) {
                    // One receipt per sender: a group's unread messages can come from several people.
                    let mut groups: Vec<(String, Vec<&str>)> = Vec::new();
                    for entry in ask.get("messages").and_then(Value::as_array).into_iter().flatten() {
                        let field = |key: &str| entry.get(key).and_then(Value::as_str).unwrap_or("");
                        match groups.iter_mut().find(|(sender, _)| sender == field("key")) {
                            Some((_, ids)) => ids.push(field("id")),
                            None => groups.push((field("key").to_owned(), vec![field("id")])),
                        }
                    }
                    for (sender, ids) in groups {
                        let sender = if chat.is_group() { sender.parse::<Jid>().ok() } else { None };
                        client.mark_as_read(&chat, sender.as_ref(), &ids).await?;
                    }
                }
                // Clears the count on the phone and on other linked devices.
                let _ = client.chat_actions().mark_chat_as_read(&chat, true, None).await;
                Ok(json!({}))
            }
            "unread" => {
                client.chat_actions().mark_chat_as_read(&chat()?, false, None).await?;
                Ok(json!({}))
            }
            "archive" => {
                let chat = chat()?;
                let actions = client.chat_actions();
                if on { actions.archive_chat(&chat, None).await? } else { actions.unarchive_chat(&chat, None).await? }
                Ok(json!({}))
            }
            "pin" => {
                let chat = chat()?;
                let actions = client.chat_actions();
                if on { actions.pin_chat(&chat).await? } else { actions.unpin_chat(&chat).await? }
                Ok(json!({}))
            }
            "mute" => {
                let chat = chat()?;
                let actions = client.chat_actions();
                if on { actions.mute_chat(&chat).await? } else { actions.unmute_chat(&chat).await? }
                Ok(json!({}))
            }
            "typing" => {
                let chat = chat()?;
                if on { client.chatstate().send_composing(&chat).await? } else { client.chatstate().send_paused(&chat).await? }
                Ok(json!({}))
            }
            "here" => {
                if on { client.presence().set_available().await? } else { client.presence().set_unavailable().await? }
                Ok(json!({}))
            }
            "watch" => {
                client.presence().subscribe(chat()?).await?;
                Ok(json!({}))
            }
            "older" => {
                let at = ask.get("at").and_then(Value::as_i64).unwrap_or(0);
                let me = ask.get("me").and_then(Value::as_bool).unwrap_or(false);
                client.fetch_message_history(&chat()?, text("id"), me, at * 1000, 50).await?;
                Ok(json!({}))
            }
            "download" => {
                let (session, ask) = (self.clone(), ask.clone());
                tokio::spawn(async move {
                    let id = ask.get("id").and_then(Value::as_str).unwrap_or("");
                    session.outbox.pass(match session.download(&client, &ask).await {
                        Ok(path) => json!({"e": "saved", "id": id, "path": path}),
                        Err(error) => json!({"e": "unsaved", "id": id, "error": error.to_string()}),
                    });
                });
                Ok(json!({}))
            }
            "picture" => self.picture(&client, text("id")).await,
            "group" => self.group(&client, &chat()?).await,
            "find" => {
                let digits: String = text("phone").chars().filter(char::is_ascii_digit).collect();
                if !(7..=15).contains(&digits.len()) {
                    bail!("Enter the whole number with its country code");
                }
                let found = client.contacts().is_on_whatsapp(&[Jid::pn(digits.as_str())]).await?;
                let Some(person) = found.into_iter().find(|person| person.is_registered) else {
                    bail!("That number is not on WhatsApp");
                };
                let jid = person.pn_jid.unwrap_or(person.jid);
                if let Some(lid) = &person.lid {
                    self.learn(&lid.user, &jid.user);
                }
                Ok(json!({"id": self.name_of(&client, &jid).await}))
            }
            _ => bail!("Unknown request"),
        }
    }

    /// Sends in the background and reports the result as an event, because a slow connection or a
    /// big file can outlast the app's patience for one answer.
    fn deliver(self: &Arc<Self>, client: Arc<Client>, to: Jid, message: wa::Message, id: &str) {
        let (session, id) = (self.clone(), id.to_owned());
        tokio::spawn(async move {
            let sent = session.hand_over(&client, &to, message, &id).await.map(|()| String::new());
            session.tell_sent(&client, &to, &id, sent).await;
        });
    }

    /// Sends under an id the app chose, so trying again after a lost answer cannot send twice.
    async fn hand_over(&self, client: &Client, to: &Jid, message: wa::Message, id: &str) -> anyhow::Result<()> {
        let options = SendOptions::default().with_message_id(MessageId::try_from(id)?);
        client.send(SendRequest::new(to, message).with_options(options)).await?;
        Ok(())
    }

    async fn tell_sent(&self, client: &Client, to: &Jid, id: &str, sent: anyhow::Result<String>) {
        let chat = self.name_of(client, to).await;
        self.outbox.push(match sent {
            Ok(raw) => json!({"e": "sent", "chat": chat, "id": id, "raw": raw}),
            Err(error) => json!({"e": "unsent", "chat": chat, "id": id, "error": error.to_string()}),
        });
    }

    fn quote(&self, ask: &Value) -> Option<wa::ContextInfo> {
        let field = |key: &str| ask.get(key).and_then(Value::as_str).filter(|value| !value.is_empty());
        let mut context = wa::ContextInfo::default();
        context.stanza_id = Some(field("quoteId")?.to_owned());
        context.participant = field("quoteKey").map(str::to_owned);
        let quoted = match field("quoteRaw").and_then(|raw| content::decode(raw).ok()) {
            Some(message) => *message.prepare_for_quote(),
            None => wa::Message::text(field("quoteText").unwrap_or("")),
        };
        context.quoted_message = MessageField::some(quoted);
        Some(context)
    }

    async fn attach(&self, client: &Client, ask: &Value) -> anyhow::Result<wa::Message> {
        let text = |key: &str| ask.get(key).and_then(Value::as_str).unwrap_or("");
        let path = PathBuf::from(text("path"));
        let size = tokio::fs::metadata(&path).await.context("That file is not there any more")?.len();
        if size > MAX_FILE {
            bail!("Files up to 100 MB can be sent");
        }
        let mut bytes = tokio::fs::read(&path).await?;
        let caption = Some(text("caption").to_owned()).filter(|caption| !caption.is_empty());
        let name = path.file_name().map(|name| name.to_string_lossy().into_owned()).unwrap_or_default();
        let ending = path.extension().map(|ending| ending.to_string_lossy().to_lowercase()).unwrap_or_default();
        let context = self.quote(ask);
        let mut message = wa::Message::default();

        if ask.get("voice").and_then(Value::as_bool) == Some(true) {
            let (path, voice) = spoken(&path).await?;
            let up = client.upload(tokio::fs::read(&path).await?, MediaType::Audio, UploadOptions::default()).await?;
            tokio::fs::remove_file(&path).await.ok();
            let mut part = wa::message::AudioMessage::default();
            part.url = Some(up.url);
            part.direct_path = Some(up.direct_path);
            part.media_key = Some(up.media_key.to_vec().into());
            part.file_enc_sha256 = Some(up.file_enc_sha256.to_vec().into());
            part.file_sha256 = Some(up.file_sha256.to_vec().into());
            part.file_length = Some(up.file_length);
            part.media_key_timestamp = Some(up.media_key_timestamp);
            part.mimetype = Some(if voice { "audio/ogg; codecs=opus" } else { "audio/mp4" }.into());
            part.seconds = ask.get("secs").and_then(Value::as_u64).and_then(|secs| u32::try_from(secs).ok());
            part.ptt = Some(voice);
            if let Some(context) = context {
                part.context_info = MessageField::some(context);
            }
            message.audio_message = MessageField::some(part);
            return Ok(message);
        }

        let picture = matches!(ending.as_str(), "jpg" | "jpeg" | "png" | "webp") && size < 40 * 1024 * 1024;
        if picture && let Ok(photo) = image::load_from_memory(&bytes) {
            // WhatsApp shows JPEG photos everywhere; the others are converted. Re-encoding also
            // leaves out the place and camera written into the file.
            let photo = if photo.width().max(photo.height()) > 2560 {
                photo.resize(2560, 2560, image::imageops::FilterType::Triangle)
            } else {
                photo
            };
            bytes = jpeg(&photo, 88)?;
            let (width, height) = (photo.width(), photo.height());
            let thumb = jpeg(&photo.thumbnail(96, 96), 60)?;
            let up = client.upload(bytes, MediaType::Image, UploadOptions::default()).await?;
            let mut part = wa::message::ImageMessage::default();
            part.url = Some(up.url);
            part.direct_path = Some(up.direct_path);
            part.media_key = Some(up.media_key.to_vec().into());
            part.file_enc_sha256 = Some(up.file_enc_sha256.to_vec().into());
            part.file_sha256 = Some(up.file_sha256.to_vec().into());
            part.file_length = Some(up.file_length);
            part.media_key_timestamp = Some(up.media_key_timestamp);
            part.mimetype = Some("image/jpeg".into());
            part.caption = caption;
            part.width = Some(width);
            part.height = Some(height);
            part.jpeg_thumbnail = Some(thumb.into());
            if let Some(context) = context {
                part.context_info = MessageField::some(context);
            }
            message.image_message = MessageField::some(part);
            return Ok(message);
        }
        if ending == "mp4" {
            let up = client.upload(bytes, MediaType::Video, UploadOptions::default()).await?;
            let mut part = wa::message::VideoMessage::default();
            part.url = Some(up.url);
            part.direct_path = Some(up.direct_path);
            part.media_key = Some(up.media_key.to_vec().into());
            part.file_enc_sha256 = Some(up.file_enc_sha256.to_vec().into());
            part.file_sha256 = Some(up.file_sha256.to_vec().into());
            part.file_length = Some(up.file_length);
            part.media_key_timestamp = Some(up.media_key_timestamp);
            part.streaming_sidecar = up.streaming_sidecar.map(Into::into);
            part.mimetype = Some("video/mp4".into());
            part.caption = caption;
            if let Some(context) = context {
                part.context_info = MessageField::some(context);
            }
            message.video_message = MessageField::some(part);
            return Ok(message);
        }
        let up = client.upload(bytes, MediaType::Document, UploadOptions::default()).await?;
        let mut part = wa::message::DocumentMessage::default();
        part.url = Some(up.url);
        part.direct_path = Some(up.direct_path);
        part.media_key = Some(up.media_key.to_vec().into());
        part.file_enc_sha256 = Some(up.file_enc_sha256.to_vec().into());
        part.file_sha256 = Some(up.file_sha256.to_vec().into());
        part.file_length = Some(up.file_length);
        part.media_key_timestamp = Some(up.media_key_timestamp);
        part.mimetype = Some(mime(&ending).into());
        part.file_name = Some(name.clone());
        part.title = Some(name);
        part.caption = caption;
        if let Some(context) = context {
            part.context_info = MessageField::some(context);
        }
        message.document_message = MessageField::some(part);
        Ok(message)
    }

    /// Fetches an attachment once and answers with where it was saved.
    async fn download(&self, client: &Client, ask: &Value) -> anyhow::Result<String> {
        let text = |key: &str| ask.get(key).and_then(Value::as_str).unwrap_or("");
        let message = content::decode(text("raw"))?;
        let base = message.get_base_message();
        let (part, ending): (&dyn Downloadable, String) = if let Some(part) = base.image_message.as_option() {
            (part, "jpg".into())
        } else if let Some(part) = base.video_message.as_option() {
            (part, "mp4".into())
        } else if let Some(part) = base.audio_message.as_option() {
            (part, if part.mimetype.as_deref().unwrap_or("").contains("ogg") { "ogg".into() } else { "m4a".into() })
        } else if let Some(part) = base.sticker_message.as_option() {
            (part, "webp".into())
        } else if let Some(part) = base.document_message.as_option() {
            let name = part.file_name.as_deref().unwrap_or("");
            let ending = Path::new(name).extension().map(|ending| content::safe(&ending.to_string_lossy())).unwrap_or_default();
            (part, if ending.is_empty() { "bin".into() } else { ending })
        } else {
            bail!("This message has no attachment");
        };
        let path = self.dir.join("media").join(format!("{}.{ending}", content::safe(text("id"))));
        if !path.exists() {
            let bytes = client.download(part, DownloadLimits::new(MAX_FILE + 1024, MAX_FILE)).await
                .map_err(|_| anyhow!("WhatsApp no longer has this file. Open it on your phone first."))?;
            let draft = path.with_extension("part");
            tokio::fs::write(&draft, bytes).await?;
            tokio::fs::rename(&draft, &path).await?;
        }
        let path = if base.audio_message.is_set() { playable(path).await } else { path };
        Ok(path.to_string_lossy().into_owned())
    }

    async fn picture(&self, client: &Client, id: &str) -> anyhow::Result<Value> {
        let jid: Jid = id.parse().map_err(|_| anyhow!("Unknown person"))?;
        let target = if jid.is_group() { ProfilePictureTarget::Group(&jid) } else { ProfilePictureTarget::Contact(&jid) };
        let found = client.pictures().lookup(ProfilePictureRequest::new(target, ProfilePictureType::Preview)).await?;
        let ProfilePictureLookup::Found(picture) = found else { return Ok(json!({"path": ""})) };
        let path = self.dir.join("media").join(format!("face-{}-{}.jpg", content::safe(id), content::safe(&picture.id)));
        if !path.exists() {
            let answer = client.http_client().execute(whatsapp_rust::http::HttpRequest::get(picture.url)).await?;
            if answer.status_code != 200 {
                bail!("The picture could not be fetched");
            }
            tokio::fs::write(&path, answer.body).await?;
        }
        Ok(json!({"path": path.to_string_lossy()}))
    }

    async fn group(&self, client: &Client, jid: &Jid) -> anyhow::Result<Value> {
        let group = client.groups().fetch_metadata(jid).await?;
        let mut people = Vec::new();
        for person in &group.participants {
            if let (Some(lid), Some(pn)) = (&person.lid, &person.phone_number) {
                self.learn(&lid.user, &pn.user);
            }
            let id = match &person.phone_number {
                Some(number) => number.to_non_ad_string(),
                None => self.name_of(client, &person.jid).await,
            };
            people.push(json!({"id": id, "admin": person.is_admin()}));
        }
        Ok(json!({"name": group.subject.unwrap_or_default(), "about": group.description.unwrap_or_default(), "people": people}))
    }
}

/// Status posts, broadcast lists and channels are not chats here.
fn skipped(jid: &Jid) -> bool {
    jid.is_status_broadcast() || jid.is_broadcast_list() || jid.is_newsletter()
}

fn user(id: &str) -> &str {
    id.split(['@', ':']).next().unwrap_or("")
}

fn target<'a>(chat: &'a Jid, sender: Option<&'a Jid>, ask: &Value) -> anyhow::Result<MessageRef<'a>> {
    let id = ask.get("id").and_then(Value::as_str).unwrap_or("");
    let me = ask.get("me").and_then(Value::as_bool).unwrap_or(false);
    Ok(MessageRef::new(chat, MessageId::try_from(id)?, if me { None } else { sender }, me)?)
}

fn jpeg(photo: &image::DynamicImage, quality: u8) -> anyhow::Result<Vec<u8>> {
    let mut out = Vec::new();
    image::codecs::jpeg::JpegEncoder::new_with_quality(&mut out, quality).encode_image(&photo.to_rgb8())?;
    Ok(out)
}

fn mime(ending: &str) -> &'static str {
    match ending {
        "pdf" => "application/pdf",
        "txt" | "md" | "log" => "text/plain",
        "csv" => "text/csv",
        "zip" => "application/zip",
        "doc" => "application/msword",
        "docx" => "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
        "xls" => "application/vnd.ms-excel",
        "xlsx" => "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        "ppt" => "application/vnd.ms-powerpoint",
        "pptx" => "application/vnd.openxmlformats-officedocument.presentationml.presentation",
        "mp3" => "audio/mpeg",
        "m4a" => "audio/mp4",
        "wav" => "audio/wav",
        "mov" => "video/quicktime",
        "gif" => "image/gif",
        "jpg" | "jpeg" => "image/jpeg",
        "png" => "image/png",
        _ => "application/octet-stream",
    }
}

/// A recording in a format WhatsApp plays, and whether it can go as a voice message. Those are Opus in an
/// Ogg file, which ffmpeg writes. A Mac without ffmpeg makes AAC, which goes as an ordinary audio message.
async fn spoken(recording: &Path) -> anyhow::Result<(PathBuf, bool)> {
    let ogg = recording.with_extension("sent.ogg");
    let done = tokio::process::Command::new("ffmpeg").args(["-v", "error", "-y", "-i"]).arg(recording)
        .args(["-c:a", "libopus", "-b:a", "32k", "-ac", "1", "-application", "voip"]).arg(&ogg).output().await;
    if done.is_ok_and(|done| done.status.success()) {
        return Ok((ogg, true));
    }
    if cfg!(target_os = "macos") {
        let m4a = recording.with_extension("sent.m4a");
        let done = tokio::process::Command::new("/usr/bin/afconvert").args(["-f", "m4af", "-d", "aac"]).arg(recording).arg(&m4a).output().await;
        if done.is_ok_and(|done| done.status.success()) {
            return Ok((m4a, false));
        }
    }
    bail!("Install ffmpeg to send voice messages")
}

/// Voice messages are Opus, which the app's player does not read. The system's converter turns
/// them into WAV; where there is none, the original is handed over.
async fn playable(path: PathBuf) -> PathBuf {
    let wav = path.with_extension("wav");
    if wav.exists() {
        return wav;
    }
    let done = if cfg!(target_os = "macos") {
        tokio::process::Command::new("/usr/bin/afconvert").args(["-d", "LEI16", "-f", "WAVE"]).arg(&path).arg(&wav).output().await
    } else {
        tokio::process::Command::new("ffmpeg").args(["-v", "error", "-y", "-i"]).arg(&path).arg(&wav).output().await
    };
    if done.is_ok_and(|done| done.status.success()) && wav.exists() { wav } else { path }
}

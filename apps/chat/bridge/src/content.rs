//! What a WhatsApp message says, in the few fields the app draws.

use base64::Engine;
use serde_json::{Map, Value, json};
use std::path::Path;
use whatsapp_rust::prelude::*;
use whatsapp_rust::waproto::whatsapp as wa;

pub fn encode(message: &wa::Message) -> String {
    base64::engine::general_purpose::STANDARD.encode(message.encode_to_vec())
}

pub fn decode(raw: &str) -> anyhow::Result<wa::Message> {
    let bytes = base64::engine::general_purpose::STANDARD.decode(raw)?;
    Ok(wa::Message::decode_from_slice(&bytes)?)
}

/// A file name made from a message id, which comes from outside.
pub fn safe(id: &str) -> String {
    id.chars().filter(|c| c.is_ascii_alphanumeric()).take(64).collect()
}

/// The fields of a message that shows as a bubble, or None for one that does not (keys,
/// reactions, protocol traffic).
pub fn fields(message: &wa::Message, id: &str, media: &Path) -> Option<Map<String, Value>> {
    let base = message.get_base_message();
    let mut out = Map::new();
    let mut set = |key: &str, value: Value| {
        out.insert(key.to_owned(), value);
    };
    let once = message.is_view_once();
    let mut thumb: Option<&[u8]> = None;
    let mut file = false;
    if once {
        // Opening these here would break the promise made to the person who sent them.
        set("kind", json!("once"));
    } else if let Some(text) = base.text_content() {
        set("kind", json!("text"));
        set("text", json!(text));
    } else if let Some(m) = base.image_message.as_option() {
        set("kind", json!("image"));
        set("text", json!(m.caption.as_deref().unwrap_or("")));
        set("mime", json!(m.mimetype.as_deref().unwrap_or("")));
        set("size", json!(m.file_length.unwrap_or(0)));
        set("w", json!(m.width.unwrap_or(0)));
        set("h", json!(m.height.unwrap_or(0)));
        thumb = m.jpeg_thumbnail.as_deref();
        file = true;
    } else if let Some(m) = base.video_message.as_option() {
        set("kind", json!(if m.gif_playback == Some(true) { "gif" } else { "video" }));
        set("text", json!(m.caption.as_deref().unwrap_or("")));
        set("mime", json!(m.mimetype.as_deref().unwrap_or("")));
        set("size", json!(m.file_length.unwrap_or(0)));
        set("secs", json!(m.seconds.unwrap_or(0)));
        set("w", json!(m.width.unwrap_or(0)));
        set("h", json!(m.height.unwrap_or(0)));
        thumb = m.jpeg_thumbnail.as_deref();
        file = true;
    } else if let Some(m) = base.audio_message.as_option() {
        set("kind", json!(if m.ptt == Some(true) { "voice" } else { "audio" }));
        set("mime", json!(m.mimetype.as_deref().unwrap_or("")));
        set("size", json!(m.file_length.unwrap_or(0)));
        set("secs", json!(m.seconds.unwrap_or(0)));
        file = true;
    } else if let Some(m) = base.document_message.as_option() {
        set("kind", json!("file"));
        set("text", json!(m.caption.as_deref().unwrap_or("")));
        let name = m.file_name.as_deref().or(m.title.as_deref()).unwrap_or("Document");
        set("name", json!(name));
        set("mime", json!(m.mimetype.as_deref().unwrap_or("")));
        set("size", json!(m.file_length.unwrap_or(0)));
        set("pages", json!(m.page_count.unwrap_or(0)));
        file = true;
    } else if let Some(m) = base.sticker_message.as_option() {
        set("kind", json!("sticker"));
        set("mime", json!(m.mimetype.as_deref().unwrap_or("")));
        set("size", json!(m.file_length.unwrap_or(0)));
        set("w", json!(m.width.unwrap_or(0)));
        set("h", json!(m.height.unwrap_or(0)));
        file = true;
    } else if let Some(m) = base.contact_message.as_option() {
        set("kind", json!("contact"));
        set("name", json!(m.display_name.as_deref().unwrap_or("Contact")));
    } else if let Some(m) = base.location_message.as_option() {
        set("kind", json!("place"));
        set("name", json!(m.name.as_deref().unwrap_or("Location")));
        set("text", json!(m.address.as_deref().unwrap_or("")));
        set("lat", json!(m.degrees_latitude.unwrap_or(0.0).to_string()));
        set("lon", json!(m.degrees_longitude.unwrap_or(0.0).to_string()));
    } else if silent(base) {
        return None;
    } else {
        set("kind", json!("other"));
    }
    if file {
        set("raw", json!(encode(base)));
    }
    if let Some(bytes) = thumb.filter(|bytes| !bytes.is_empty()) {
        let path = media.join(format!("thumb-{}.jpg", safe(id)));
        if path.exists() || std::fs::write(&path, bytes).is_ok() {
            set("thumb", json!(path.to_string_lossy()));
        }
    }
    if let Some(context) = base.context_info() {
        if context.is_forwarded == Some(true) {
            set("forwarded", json!(true));
        }
        if let (Some(quoted), Some(stanza)) = (context.quoted_message.as_option(), context.stanza_id.as_deref()) {
            set("quoteId", json!(stanza));
            set("quoteFrom", json!(context.participant.as_deref().unwrap_or("")));
            set("quoteText", json!(summary(quoted)));
        }
    }
    Some(out)
}

/// True for traffic that has no bubble of its own.
fn silent(base: &wa::Message) -> bool {
    let mut rest = base.clone();
    rest.sender_key_distribution_message = Default::default();
    rest.fast_ratchet_key_sender_key_distribution_message = Default::default();
    rest.message_context_info = Default::default();
    rest.encode_to_vec().is_empty()
        || base.reaction_message.is_set()
        || base.protocol_message.is_set()
        || base.enc_reaction_message.is_set()
        || base.poll_update_message.is_set()
        || base.keep_in_chat_message.is_set()
        || base.pin_in_chat_message.is_set()
}

/// One line for a quote or a notification.
pub fn summary(message: &wa::Message) -> String {
    let base = message.get_base_message();
    if let Some(text) = base.text_content().or_else(|| base.get_caption()).filter(|text| !text.is_empty()) {
        return text.chars().take(300).collect();
    }
    let name = if base.image_message.is_set() {
        "Photo"
    } else if base.video_message.is_set() {
        "Video"
    } else if base.audio_message.is_set() {
        "Voice message"
    } else if let Some(document) = base.document_message.as_option() {
        return document.file_name.clone().unwrap_or_else(|| "Document".to_owned());
    } else if base.sticker_message.is_set() {
        "Sticker"
    } else if base.contact_message.is_set() {
        "Contact"
    } else if base.location_message.is_set() {
        "Location"
    } else {
        "Message"
    };
    name.to_owned()
}

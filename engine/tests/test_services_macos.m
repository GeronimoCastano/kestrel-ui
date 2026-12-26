#import "../src/platform/services_macos.m"
#include <assert.h>

/* The store of an isolated run, which db.c provides in the engine. */
static char stored_key[64], stored_text[64];
bool kui_isolated(void) { return getenv("KUI_HEADLESS") != NULL; }
KuiDb kui_db_preferences(void) { return 1; }
int kui_db_put_text(KuiDb db, const char *key, const char *value) {
    (void)db;
    strlcpy(stored_key, key, sizeof(stored_key));
    strlcpy(stored_text, value, sizeof(stored_text));
    return 0;
}
int kui_db_read_text(KuiDb db, const char *key) {
    (void)db;
    return strcmp(key, stored_key) == 0 ? (int)strlen(stored_text) : -1;
}
int kui_db_read_byte(KuiDb db, int index) { (void)db; return (unsigned char)stored_text[index]; }

static NSString *text(int length) {
    NSMutableData *bytes = [NSMutableData data];
    for (int i=0;i<length;i++) {
        unsigned char byte = kui_mac_text_byte(i);
        [bytes appendBytes:&byte length:1];
    }
    return [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
}

int main(void) {
    @autoreleasepool {
        NSString *key = NSUUID.UUID.UUIDString;
        const char *name = key.UTF8String;
        unsetenv("KUI_HEADLESS");
        assert(kui_mac_defaults_write(name,"[42,562949953421311]"));
        assert([text(kui_mac_defaults_read(name)) isEqual:@"[42,562949953421311]"]);
        assert(!kui_mac_defaults_write(name,"[null]"));
        assert(kui_mac_defaults_write(name,"42"));
        assert([text(kui_mac_defaults_read(name)) isEqual:@"42"]);
        assert(kui_mac_defaults_write(name,"\"Example\""));
        assert([text(kui_mac_defaults_read(name)) isEqual:@"\"Example\""]);
        [NSUserDefaults.standardUserDefaults removeObjectForKey:key];
        setenv("KUI_HEADLESS","1",1);
        /* An isolated run reads back what it wrote, and the person's defaults stay as they were. */
        assert(kui_mac_defaults_read(name)==0);
        assert(kui_mac_defaults_write(name,"42"));
        assert([text(kui_mac_defaults_read(name)) isEqual:@"42"]);
        assert([NSUserDefaults.standardUserDefaults objectForKey:key]==nil);
        assert(kui_mac_layout_select("")==0);
        assert(kui_mac_layout_names()>0);
        int us=kui_mac_layout_select("com.apple.keylayout.US");
        assert(us>0 && [text(kui_mac_layout_id(us)) isEqual:@"com.apple.keylayout.US"]);
        assert([text(kui_mac_layout_key(kVK_ANSI_Semicolon)) isEqual:@";"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_Semicolon,false,false,false)) isEqual:@";"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_Semicolon,true,false,false)) isEqual:@":"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_A,false,false,false)) isEqual:@"a"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_A,true,false,false)) isEqual:@"A"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_1,true,false,false)) isEqual:@"!"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_1,false,true,false)) isEqual:@"¡"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_A,false,false,true)) isEqual:@"A"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_A,true,false,true)) isEqual:@"A"]);
        assert(kui_mac_layout_select("com.apple.keylayout.LatinAmerican")>0);
        assert([text(kui_mac_layout_key(kVK_ANSI_Semicolon)) isEqual:@"Ñ"]);
        assert([text(kui_mac_layout_key(kVK_ANSI_RightBracket)) isEqual:@"+"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_Semicolon,false,false,false)) isEqual:@"ñ"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_Semicolon,true,false,false)) isEqual:@"Ñ"]);
        assert(kui_mac_layout_select("com.apple.keylayout.ABC-AZERTY")>0);
        assert([text(kui_mac_layout_character(kVK_ANSI_1,false,false,false)) isEqual:@"&"]);
        assert([text(kui_mac_layout_character(kVK_ANSI_1,true,false,false)) isEqual:@"1"]);
        assert(kui_mac_layout_select("missing")==0);
        kui_mac_watch_key(kVK_ANSI_A);
        kui_mac_watch_key(kVK_ANSI_D);
        observeKey(kVK_ANSI_A,true);
        observeKey(kVK_ANSI_A,true);
        observeKey(kVK_ANSI_S,true);
        observeKey(kVK_ANSI_D,true);
        observeKey(kVK_ANSI_A,false);
        observeKey(kVK_ANSI_D,false);
        assert(kui_mac_peak_count()==2 && !kui_mac_peak_key(kVK_ANSI_S));
        observeKey(kVK_ANSI_D,true);
        assert(kui_mac_peak_count()==1 && !kui_mac_peak_key(kVK_ANSI_A));
        kui_mac_monitor(false);
        assert(kui_mac_peak_count()==0);
    }
}

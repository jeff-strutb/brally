/* setup.m: what a Mac release of a game starts with (AppKit).
 *
 * The app is Contents/MacOS/NAME (this) beside the game itself, or for Top Gear
 * Rally each cartridge's game. When the game's data is there (Application
 * Support/NAME/data) this becomes the game at once, before any window. Else:
 *
 *   1 the player's own dumps the game needs, checked by MD5; one that does not
 *     match is used only after a warning the player accepts
 *   2 the data made from them (core/setup.c), with progress
 *   3 ready: the dumps can be put away; Play
 *
 * After an update that reads the converted data differently, it is converted
 * again from the data folder itself, with nothing asked (rb_update).
 * The Option key held at launch, or --setup, asks for the dumps again (another
 * cartridge, say). The data is not in the app: that would break its signature.
 * The saves are beside the app, in "NAME Saves" (rb_game_saves).
 *
 * For a scripted run: --bin FILE --cue FILE --rom FILE --rom-jpn FILE, and --go
 * starts. RB_SNAPSHOT=DIR writes each page the window shows to DIR as a PNG.
 * Built for one game each: RB_GAME, RB_STAMP (release/build.sh). */
#import <Cocoa/Cocoa.h>
#include <stdatomic.h>
#include <unistd.h>
#include "rb.h"

#ifndef RB_GAME
#define RB_GAME RB_REMASTERED
#endif
#ifndef RB_STAMP
#define RB_STAMP "development"
#endif

/* the game, beside this program */
static void game_path(int region, char *out, size_t n)
{
    snprintf(out, n, "%s/%s", NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent.fileSystemRepresentation,
             rb_game_exe(RB_GAME, region));
}

static const char *data_dir(void)
{
    static char d[2048];
    if (!d[0]) {
        const char *e = getenv("RB_DATADIR");               /* (checks: a folder of their own) */
        NSString *base = [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES) firstObject];
        if (e)
            snprintf(d, sizeof d, "%s", e);
        else
            snprintf(d, sizeof d, "%s/%s/data", base.fileSystemRepresentation, rb_game_name(RB_GAME));
    }
    return d;
}

/* the player's saves, beside the app: "NAME Saves" */
static void game_saves(void)
{
    NSString *user = [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES) firstObject];
    NSString *name = @(rb_game_name(RB_GAME)), *beside = NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent;
    rb_game_saves(RB_GAME, [beside stringByAppendingPathComponent:[name stringByAppendingString:@" Saves"]].fileSystemRepresentation,
                  [[user stringByAppendingPathComponent:name] stringByAppendingPathComponent:@"saves.txt"].fileSystemRepresentation,
                  user.fileSystemRepresentation);
}

int rb_host_icon(char *path, size_t n) { (void)path, (void)n; return 0; }      /* (the app has its own) */

int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t errlen)
{
    char exe[2048];
    (void)game;
    @autoreleasepool {
        game_path(region, exe, sizeof exe);
    }
    return rb_convert_with(exe, data, work, err, errlen);
}

@interface Setup : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong) NSWindow *window;
@property BOOL updating, go, busy;
@property (strong) NSMutableDictionary<NSString *, NSString *> *files;     /* by row: bin, cue, rom, romjpn */
@property BOOL unchecked;                     /* dumps that do not match, the player's choice */
@property (strong) NSMutableDictionary<NSString *, NSTextField *> *rows;
@property (strong) NSButton *goButton;
@property (strong) NSProgressIndicator *bar;
@property (strong) NSTextField *status;
@end

static volatile int g_cancel;
static int g_checks;             /* hashes still running (the main thread's) */
/* each file's check, made once when it is chosen and kept, by row: 0 none, 1 running, 2 done */
static int g_state[4];
static rb_check g_res[4];

static NSArray<NSString *> *all_keys(void) { return @[ @"bin", @"cue", @"rom", @"romjpn" ]; }
static int key_index(NSString *key) { return (int)[all_keys() indexOfObject:key]; }
/* the rows this game has, in the page's order */
static NSArray<NSString *> *needed(void)
{
    NSMutableArray<NSString *> *k = [NSMutableArray new];
    if (rb_needs_rom(RB_GAME)) [k addObject:@"rom"];
    if (rb_needs_rom_jpn(RB_GAME)) [k addObject:@"romjpn"];
    if (rb_needs_disc(RB_GAME)) [k addObjectsFromArray:@[ @"bin", @"cue" ]];
    return k;
}

static NSTextField *label(NSString *s, CGFloat size, BOOL bold)
{
    NSTextField *t = [NSTextField wrappingLabelWithString:s];
    t.font = bold ? [NSFont boldSystemFontOfSize:size] : [NSFont systemFontOfSize:size];
    t.selectable = YES;
    return t;
}

static NSTextField *mono(NSString *s)
{
    NSTextField *t = [NSTextField labelWithString:s];
    t.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    t.textColor = NSColor.secondaryLabelColor;
    t.selectable = YES;
    return t;
}

static NSStackView *vstack(NSArray<NSView *> *views, CGFloat spacing)
{
    NSStackView *s = [NSStackView stackViewWithViews:views];
    s.orientation = NSUserInterfaceLayoutOrientationVertical;
    s.alignment = NSLayoutAttributeLeading;
    s.spacing = spacing;
    return s;
}

static NSStackView *hstack(NSArray<NSView *> *views)
{
    NSStackView *s = [NSStackView stackViewWithViews:views];
    s.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    s.spacing = 8;
    return s;
}

static void progress_cb(void *ctx, double f, const char *s)
{
    Setup *b = (__bridge Setup *)ctx;
    NSString *str = s ? @(s) : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        b.bar.doubleValue = f * 100;
        if (str && !g_cancel)
            b.status.stringValue = str;
    });
}

@implementation Setup

- (void)applicationDidFinishLaunching:(NSNotification *)n
{
    NSMenu *bar = [NSMenu new], *app = [NSMenu new];
    NSMenuItem *item = [NSMenuItem new];
    [app addItemWithTitle:[NSString stringWithFormat:@"Quit %s", rb_game_name(RB_GAME)] action:@selector(terminate:) keyEquivalent:@"q"];
    item.submenu = app;
    [bar addItem:item];
    NSApp.mainMenu = bar;
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 620, rb_needs_rom_jpn(RB_GAME) ? 600 : 440)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                                backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @(rb_game_name(RB_GAME));
    self.window.delegate = self;
    [self.window center];
    if (self.updating)
        [self update];
    else
        [self showDumps:nil];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }

/* closed while it works: it stops first, and cleans up after itself */
- (BOOL)windowShouldClose:(NSWindow *)w
{
    if (self.busy)
        g_cancel = 1;
    return !self.busy;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)a
{
    if (self.busy)
        g_cancel = 1;
    return self.busy ? NSTerminateCancel : NSTerminateNow;
}

- (void)setPage:(NSView *)content buttons:(NSArray<NSButton *> *)buttons
{
    NSView *root = [NSView new];
    NSStackView *bb = hstack(buttons);
    content.translatesAutoresizingMaskIntoConstraints = NO;
    bb.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:content];
    [root addSubview:bb];
    [NSLayoutConstraint activateConstraints:@[
        [content.topAnchor constraintEqualToAnchor:root.topAnchor constant:24],
        [content.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:28],
        [content.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-28],
        [bb.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-20],
        [bb.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-20],
        [content.bottomAnchor constraintLessThanOrEqualToAnchor:bb.topAnchor constant:-16],
    ]];
    self.window.contentView = root;
    [self snapshot];
}

- (void)snapshot
{
    static int n;
    NSString *dir = NSProcessInfo.processInfo.environment[@"RB_SNAPSHOT"];
    if (!dir)
        return;
    int k = ++n;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        NSView *v = self.window.contentView;
        NSRect r = v.bounds;
        NSImage *pdf = [[NSImage alloc] initWithData:[v dataWithPDFInsideRect:r]];
        NSImage *img = [[NSImage alloc] initWithSize:r.size];
        [v.effectiveAppearance performAsCurrentDrawingAppearance:^{
            [img lockFocus];
            [NSColor.windowBackgroundColor setFill];
            NSRectFill(r);
            [pdf drawInRect:r];
            [img unlockFocus];
        }];
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithData:img.TIFFRepresentation];
        [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:[dir stringByAppendingPathComponent:[NSString stringWithFormat:@"page%02d.png", k]] atomically:YES];
    });
}

- (NSButton *)button:(NSString *)t action:(SEL)a
{
    NSButton *b = [NSButton buttonWithTitle:t target:self action:a];
    return b;
}

/* ---- 1: the player's dumps ------------------------------------------------------------------- */
- (NSView *)row:(NSString *)key title:(NSString *)title expect:(NSString *)md5
{
    NSButton *b = [self button:@"Choose..." action:@selector(chooseFile:)];
    b.identifier = key;
    NSTextField *state = mono(@"No file chosen");
    state.lineBreakMode = NSLineBreakByTruncatingMiddle;
    self.rows[key] = state;
    return vstack(@[ hstack(@[ label(title, 13, YES), b ]),
                     mono([NSString stringWithFormat:@"Expected MD5  %@", md5]),
                     state ], 4);
}

- (void)showDumps:(id)s
{
    NSMutableArray<NSView *> *v = [NSMutableArray new];
    NSString *intro = RB_GAME == RB_BOSS_RALLY
        ? @"The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: "
          @"a BIN/CUE image of the retail Boss Rally CD (choose the .bin and the .cue each)."
        : RB_GAME == RB_TOP_GEAR_RALLY
        ? @"The game's data is copyrighted, so it is not included. The first time you play, it is made from your own copy: a ROM "
          @"of a Top Gear Rally cartridge (.z64, .v64 or .n64), the USA's, Europe's or Japan's. You play that cartridge's game."
        : @"The games' data is copyrighted, so it is not included. The first time you play, it is made from your own copies: ROMs "
          @"of the Top Gear Rally (USA) and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the "
          @"retail Boss Rally CD (choose the .bin and the .cue each).";
    self.rows = [NSMutableDictionary new];
    [v addObject:label(rb_needs_disc(RB_GAME) && rb_needs_rom(RB_GAME) ? @"Your copies of the games" : @"Your copy of the game", 20, YES)];
    [v addObject:label(intro, 13, NO)];
    for (NSString *k in needed()) {
        if ([k isEqualToString:@"rom"] && RB_GAME == RB_TOP_GEAR_RALLY)
            [v addObject:[self row:k title:@"Top Gear Rally: cartridge ROM"
                            expect:@"USA " RB_TGR_ROM_MD5 "\n              Europe " RB_TGR_EUR_MD5
                                   "\n              Japan " RB_TGR_JPN_MD5]];
        else if ([k isEqualToString:@"rom"])
            [v addObject:[self row:k title:@"Top Gear Rally (USA): cartridge ROM" expect:@RB_TGR_ROM_MD5]];
        else if ([k isEqualToString:@"romjpn"])
            [v addObject:[self row:k title:@"Top Gear Rally (Japan): cartridge ROM" expect:@RB_TGR_JPN_MD5]];
        else if ([k isEqualToString:@"bin"])
            [v addObject:[self row:k title:@"Boss Rally: disc image (.bin)" expect:@RB_BR_BIN_MD5]];
        else
            [v addObject:[self row:k title:@"Boss Rally: cue sheet (.cue)" expect:@RB_BR_CUE_MD5]];
    }
    NSButton *quit = [self button:@"Quit" action:@selector(terminate:)];
    self.goButton = [self button:@"Set Up" action:@selector(setUp:)];
    self.goButton.keyEquivalent = @"\r";
    [self setPage:vstack(v, 14) buttons:@[ quit, self.goButton ]];
    /* the kept results; a file named on the command line, never checked, is checked this once */
    for (NSString *k in needed()) {
        if (self.files[k] && g_state[key_index(k)] == 0)
            [self check:k path:self.files[k]];
        else
            [self showRow:k];
    }
    [self updateGo];
}

/* the chosen dumps that do not match, by name; empty when all do */
- (NSArray<NSString *> *)mismatched
{
    NSMutableArray<NSString *> *m = [NSMutableArray new];
    for (NSString *k in needed())
        if (!g_res[key_index(k)].ok)
            [m addObject:self.files[k].lastPathComponent];
    return m;
}

/* every dump the game needs is chosen and checked (matching or not) */
- (void)updateGo
{
    BOOL all = g_checks == 0;
    for (NSString *k in needed())
        all = all && self.files[k];
    self.goButton.enabled = all;
    if (all && self.go) {
        self.go = NO;
        [self setUp:nil];
    }
}

- (void)chooseFile:(NSButton *)b
{
    NSString *key = b.identifier;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.canChooseFiles = YES;
    p.canChooseDirectories = NO;
    [p beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK)
            [self check:key path:p.URL.path];     /* this file alone: no other row is touched */
    }];
}

/* a row's line from its kept check: never hashes anything */
- (void)showRow:(NSString *)key
{
    int i = key_index(key);
    NSTextField *row = self.rows[key];
    NSString *name = self.files[key].lastPathComponent;
    rb_check c = g_res[i];
    if (!row || !name)
        return;
    if (g_state[i] == 1) {
        row.stringValue = [NSString stringWithFormat:@"%@: checking...", name];
        row.textColor = NSColor.secondaryLabelColor;
    } else if (g_state[i] == 2) {
        NSString *verdict = c.ok ? @"✓ matches" : @"✗ does not match";
        NSString *note = c.note[0] ? [NSString stringWithFormat:@"\n%s", c.note] : @"";
        row.stringValue = [NSString stringWithFormat:@"%@\nYour file's MD5  %s  %@%@", name, c.md5, verdict, note];
        row.textColor = c.ok ? NSColor.systemGreenColor : NSColor.systemRedColor;
    }
}

- (void)check:(NSString *)key path:(NSString *)path
{
    int i = key_index(key);
    self.files[key] = path;
    g_state[i] = 1;
    [self showRow:key];
    g_checks++;
    [self updateGo];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        rb_check cc;
        const char *p = path.fileSystemRepresentation;
        if (i == 0)
            rb_check_bin(p, &cc, NULL, NULL, NULL);
        else if (i == 1)
            rb_check_cue(p, &cc);
        else
            rb_check_rom(p, &cc, NULL, NULL, NULL);
        if (RB_GAME == RB_REMASTERED && i >= 2)
            rb_check_want(&cc, i == 2 ? RB_USA : RB_JAPAN);
        dispatch_async(dispatch_get_main_queue(), ^{
            g_checks--;
            if ([self.files[key] isEqualToString:path]) {   /* (a file chosen since replaces this one's result) */
                g_res[i] = cc;
                g_state[i] = 2;
                [self showRow:key];
            }
            [self snapshot];
            [self updateGo];
        });
    });
}

/* ---- 2: the data ------------------------------------------------------------------------------- */
- (void)setUp:(id)s
{
    NSArray<NSString *> *bad = [self mismatched];
    self.unchecked = bad.count > 0;
    if (!bad.count) {
        [self start];
        return;
    }
    NSAlert *a = [NSAlert new];
    a.alertStyle = NSAlertStyleCritical;
    a.messageText = bad.count == 1 ? @"This file does not match. Use it anyway?" : @"These files do not match. Use them anyway?";
    a.informativeText = [NSString stringWithFormat:@"%@\n\n%s is made for the dumps whose MD5s it lists. A file that does not match "
                                                   @"may be another version of the game, a modified copy or a bad dump: the setup may "
                                                   @"fail, or the game may not work properly.", [bad componentsJoinedByString:@"\n"],
                                                   rb_game_name(RB_GAME)];
    [a addButtonWithTitle:@"Cancel"];
    [a addButtonWithTitle:@"Use Anyway"];
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r == NSAlertSecondButtonReturn)
            dispatch_async(dispatch_get_main_queue(), ^{ [self start]; });   /* (after this sheet closes) */
    }];
}

- (void)workPage:(NSString *)title buttons:(NSArray<NSButton *> *)b
{
    self.bar = [NSProgressIndicator new];
    self.bar.indeterminate = NO;
    self.bar.minValue = 0;
    self.bar.maxValue = 100;
    [self.bar.widthAnchor constraintEqualToConstant:540].active = YES;
    self.status = label(@"Starting", 13, NO);
    [self setPage:vstack(@[ label(title, 20, YES), self.bar, self.status ], 14) buttons:b];
    g_cancel = 0;
    self.busy = YES;
}

- (void)start
{
    NSDictionary<NSString *, NSString *> *f = [self.files copy];
    int unchecked = self.unchecked;
    [self workPage:[NSString stringWithFormat:@"Setting up %s", rb_game_name(RB_GAME)]
           buttons:@[ [self button:@"Cancel" action:@selector(cancel:)] ]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        rb_job job = { 0 };
        char err[1024] = "";
        job.game = RB_GAME;
        job.bin = f[@"bin"].fileSystemRepresentation;
        job.cue = f[@"cue"].fileSystemRepresentation;
        job.rom = f[@"rom"].fileSystemRepresentation;
        job.rom_jpn = f[@"romjpn"].fileSystemRepresentation;
        job.data_dir = data_dir();
        job.stamp = RB_STAMP;
        job.unchecked = unchecked;
        int ok = rb_setup(&job, progress_cb, (__bridge void *)self, &g_cancel, err, sizeof err);
        NSString *e = @(err);
        dispatch_async(dispatch_get_main_queue(), ^{ self.busy = NO; [self showResult:ok error:e]; });
    });
}

- (void)cancel:(NSButton *)b
{
    g_cancel = 1;
    b.enabled = NO;
    self.status.stringValue = @"Stopping...";
}

/* another build of the game made this data: converted again, then the game */
- (void)update
{
    [self workPage:[NSString stringWithFormat:@"Updating %s", rb_game_name(RB_GAME)] buttons:@[]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char err[1024] = "";
        int ok = rb_update(RB_GAME, data_dir(), RB_STAMP, progress_cb, (__bridge void *)self, &g_cancel, err, sizeof err);
        NSString *e = @(err);
        dispatch_async(dispatch_get_main_queue(), ^{
            self.busy = NO;
            if (ok)
                [self play:nil];
            else
                [self showResult:0 error:e];
        });
    });
}

/* ---- 3: the result ------------------------------------------------------------------------------ */
- (void)showResult:(int)ok error:(NSString *)err
{
    NSButton *quit = [self button:@"Quit" action:@selector(terminate:)];
    if (ok) {
        NSButton *play = [self button:@"Play" action:@selector(play:)];
        play.keyEquivalent = @"\r";
        [self setPage:vstack(@[
            label([NSString stringWithFormat:@"%s is ready", rb_game_name(RB_GAME)], 20, YES),
            label(needed().count > 1 ? @"The files you chose are no longer needed to play. You can archive them or remove them from this Mac."
                                     : @"The file you chose is no longer needed to play. You can archive it or remove it from this Mac.", 13, YES),
            label(@"Keep a copy somewhere: you would need it again to set the game up on another computer or device. Updates to the "
                  @"game do not need it.", 13, NO),
            /* what the game has beyond the original's own screens (ports/: PORT.md, README.md) */
            label(RB_GAME == RB_BOSS_RALLY ? @"View, Enter Full Screen (Control-Command-F) fills the screen."
                  : RB_GAME == RB_REMASTERED ? @"View, Enter Full Screen (Control-Command-F) fills the screen. Escape opens the pause screen, "
                                               @"with the controls, graphics and sound; Quit Game is there too."
                  : @"View, Enter Full Screen (Control-Command-F) fills the screen. Options, Keys and Pad sets the keys and pad buttons; "
                    @"Escape on the main menu, or the pause menu's Exit Game, quits. To play another cartridge's game, hold Option as you "
                    @"open the app.", 13, NO),
            label(@"The game's data is in:", 12, NO), mono(@(data_dir())) ], 14) buttons:@[ quit, play ]];
        return;
    }
    NSButton *back = [self button:@"Back" action:@selector(showDumps:)];
    back.keyEquivalent = @"\r";
    if (g_cancel) {
        [self setPage:vstack(@[ label(@"The setup was cancelled", 20, YES), label(@"Nothing was left behind.", 13, NO) ], 14)
              buttons:@[ quit, back ]];
        return;
    }
    NSTextField *msg = label([NSString stringWithFormat:@"Error: %@", err.length ? err : @"the setup failed."], 13, NO);
    NSMutableArray<NSView *> *v = [NSMutableArray arrayWithArray:@[
        label([NSString stringWithFormat:@"%s could not be set up", rb_game_name(RB_GAME)], 20, YES), msg ]];
    msg.textColor = NSColor.systemRedColor;
    if (self.unchecked)
        [v addObject:label([NSString stringWithFormat:@"Files that do not match were used (%@), which is the likely cause. Choose the "
                                                      @"matching dumps and try again.", [[self mismatched] componentsJoinedByString:@", "]], 13, NO)];
    [self setPage:vstack(v, 14) buttons:@[ quit, back ]];
}

/* the app again, now with its data: it becomes the game (main).  (This process has a window server connection of
 * its own by now, which a game started in its place would trip on) */
- (void)play:(id)s
{
    NSWorkspaceOpenConfiguration *c = [NSWorkspaceOpenConfiguration configuration];
    c.createsNewApplicationInstance = YES;
    if (getenv("RB_DATADIR"))
        c.environment = @{ @"RB_DATADIR" : @(getenv("RB_DATADIR")) };      /* (a check's own data folder) */
    [NSWorkspace.sharedWorkspace openApplicationAtURL:NSBundle.mainBundle.bundleURL configuration:c
                                    completionHandler:^(NSRunningApplication *a, NSError *e) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (a)
                [NSApp terminate:nil];
            else
                [[NSAlert alertWithError:e] runModal];
        });
    }];
}

- (void)terminate:(id)s { [NSApp terminate:nil]; }

@end

int main(int argc, char **argv)
{
    @autoreleasepool {
        Setup *b = [Setup new];
        int i, region = 0, state, again = (CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & kCGEventFlagMaskAlternate) != 0;
        b.files = [NSMutableDictionary new];
        for (i = 1; i < argc; i++) {
            NSString *k = [@(argv[i]) stringByReplacingOccurrencesOfString:@"-" withString:@""];      /* --rom-jpn: romjpn */
            if (!strcmp(argv[i], "--setup"))
                again = 1;
            else if (!strcmp(argv[i], "--go"))
                b.go = YES;
            else if (i + 1 < argc && !strncmp(argv[i], "--", 2) && [all_keys() containsObject:k])
                b.files[k] = @(argv[++i]);
        }
        state = rb_data_state(RB_GAME, data_dir(), RB_STAMP, &region);
        if (state == RB_DATA_READY && !again && !b.files.count) {
            char exe[2048];
            game_path(region, exe, sizeof exe);
            rb_game_env(RB_GAME, data_dir());
            game_saves();
            execv(exe, argv);                 /* (Contents/MacOS/...: it is this app still) */
            fprintf(stderr, "setup: cannot start %s\n", exe);
        }
        b.updating = state == RB_DATA_OLD && !again && !b.files.count;
        NSApplication *app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        app.delegate = b;
        [app run];
    }
    return 0;
}

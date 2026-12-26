/* main.m: the release builder's macOS front end (AppKit).
 *
 *   1 which game: Boss Rally, Top Gear Rally, or Top Gear Rally Remastered
 *   2 (Remastered) what to build for: the Mac, the iPhone and iPad (signed
 *     with the player's own Xcode signing when this Mac has it, else an
 *     unsigned .ipa), or Android on ARM or x86-64 (a signed .apk); the other
 *     two build for the Mac
 *   3 the player's own dumps the game needs (the Top Gear Rally ROM, the Boss
 *     Rally BIN and cue), checked by MD5, and the folder to build into; a dump
 *     that does not match builds only after a warning the player accepts
 *   4 the build (core/build.c), with progress
 *   5 the result: the app, .ipa or .apk, or the error that stopped it
 *
 * Arguments fill in the choices for a scripted run:
 *   --game br|tgr|remastered  --target mac|ios|android|android-x86_64  --dest DIR  --bin FILE  --cue FILE  --rom FILE  --rom-jpn FILE
 * RB_SNAPSHOT=DIR writes each page the window shows to DIR as a PNG.
 */
#import <Cocoa/Cocoa.h>
#include <stdatomic.h>
#include "rb.h"

/* the pieces in Resources/payload */
int rb_host_payload(const char *name, char *path, size_t n, char *err, size_t errlen)
{
    @autoreleasepool {
        static NSDictionary<NSString *, NSString *> *map;
        if (!map)
            map = @{ @"brally64": @"brally64", @"tgrally": @"tgrally", @"tgrally-eur": @"tgrally-eur",
                     @"tgrally-jpn": @"tgrally-jpn", @"remastered": @"remastered",
                     @"icon": @"AppIcon.icns", @"ios-app": @"ios/app", @"ios-sign": @"ios_sign.sh",
                     @"android-arm64": @"android-arm64.apk", @"android-x86_64": @"android-x86_64.apk" };
        NSString *rel = map[@(name)];
        NSString *src = rel ? [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:
                                  [@"payload" stringByAppendingPathComponent:rel]] : nil;
        if (!src || ![NSFileManager.defaultManager fileExistsAtPath:src]) {
            snprintf(err, errlen, "the builder is missing its copy of the game (%s); download it again", name);
            return 0;
        }
        snprintf(path, n, "%s", src.fileSystemRepresentation);
        return 1;
    }
}

@interface Builder : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong) NSWindow *window;
@property (strong) NSView *page;
@property int game, target;
@property (copy) NSString *signing;          /* the iPhone build's signing, nil: unsigned */
@property BOOL destChosen;                    /* else the target's own: Applications, or the Desktop for an .ipa or .apk */
@property (copy) NSString *dest, *bin, *cue, *rom, *romJpn;
@property BOOL binOK, cueOK, romOK, romJpnOK;
@property BOOL unchecked;                     /* building from dumps that do not match, the player's choice */
@property int romRegion;
@property (strong) NSTextField *destLabel;
@property (strong) NSMutableDictionary<NSString *, NSTextField *> *rows;
@property (strong) NSButton *buildButton;
@property (strong) NSProgressIndicator *bar;
@property (strong) NSTextField *status;
@property (copy) NSString *lastStatus;
@end

static volatile int g_cancel;
static atomic_int g_checks;      /* hashes still running */
/* each file's check, made once when it is chosen and kept, by row: 0 none, 1 running, 2 done */
static NSArray<NSString *> *g_keys;
static int g_state[4];
static rb_check g_res[4];
static int key_index(NSString *key)
{
    if (!g_keys)
        g_keys = @[ @"bin", @"cue", @"rom", @"romjpn" ];
    return (int)[g_keys indexOfObject:key];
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
    Builder *b = (__bridge Builder *)ctx;
    NSString *str = s ? @(s) : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        b.bar.doubleValue = f * 100;
        if (str)
            b.status.stringValue = str;
    });
}

@implementation Builder

- (void)applicationDidFinishLaunching:(NSNotification *)n
{
    NSMenu *bar = [NSMenu new], *app = [NSMenu new];
    NSMenuItem *item = [NSMenuItem new];
    [app addItemWithTitle:@"Quit Rally Builder" action:@selector(terminate:) keyEquivalent:@"q"];
    item.submenu = app;
    [bar addItem:item];
    NSApp.mainMenu = bar;

    self.game = RB_REMASTERED;
    self.dest = [NSSearchPathForDirectoriesInDomains(NSApplicationDirectory, NSUserDomainMask, YES) firstObject];
    {
        NSArray<NSString *> *a = NSProcessInfo.processInfo.arguments;
        NSUInteger i;
        for (i = 1; i + 1 < a.count; i++) {
            NSString *k = a[i], *v = a[i + 1];
            if ([k isEqualToString:@"--game"])
                self.game = [v isEqualToString:@"br"] ? RB_BOSS_RALLY : [v isEqualToString:@"tgr"] ? RB_TOP_GEAR_RALLY : RB_REMASTERED;
            else if ([k isEqualToString:@"--target"]) self.target = rb_android_arg(v.UTF8String, [v isEqualToString:@"ios"] ? RB_IOS : RB_MACOS);
            else if ([k isEqualToString:@"--dest"]) { self.dest = v; self.destChosen = YES; }
            else if ([k isEqualToString:@"--bin"]) self.bin = v;
            else if ([k isEqualToString:@"--cue"]) self.cue = v;
            else if ([k isEqualToString:@"--rom"]) self.rom = v;
            else if ([k isEqualToString:@"--rom-jpn"]) self.romJpn = v;
            else continue;
            i++;
        }
    }
    if (self.game != RB_REMASTERED)
        self.target = RB_MACOS;
    [self pickTargetValue:self.target];
    {
        char d[512];
        self.signing = rb_ios_signing(d, sizeof d) ? @(d) : nil;
    }
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 620, 560)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                                backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"Rally Builder";
    self.window.delegate = self;
    [self.window center];
    [self showGame];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }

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

/* ---- 1: which game ------------------------------------------------------------------------------ */
- (void)showGame
{
    static const char *const what[] = {
        "The 1999 PC game, from your retail CD (BIN/CUE), with its CD soundtrack.",
        "The 1997 Nintendo 64 game, from your cartridge ROM: USA, Europe or Japan.",
        "Top Gear Rally's menus (the USA's and Japan's) with Boss Rally's engine running the races. "
        "For the Mac, the iPhone and iPad, or Android.",
    };
    NSMutableArray<NSView *> *v = [NSMutableArray arrayWithArray:@[
        label(@"Rally Builder", 20, YES),
        label(@"Rally Builder makes a native build of a game from your own copy of it. Choose the game.", 13, NO),
    ]];
    for (int g = RB_BOSS_RALLY; g <= RB_REMASTERED; g++) {
        NSButton *r = [NSButton radioButtonWithTitle:@(rb_game_name(g)) target:self action:@selector(pickGame:)];
        NSTextField *t = label(@(what[g]), 12, NO);
        r.tag = g;
        r.state = g == self.game ? NSControlStateValueOn : NSControlStateValueOff;
        t.textColor = NSColor.secondaryLabelColor;
        [t.widthAnchor constraintEqualToConstant:520].active = YES;
        [v addObject:vstack(@[ r, t ], 2)];
    }
    NSButton *next = [self button:@"Continue" action:@selector(fromGame:)];
    next.keyEquivalent = @"\r";
    [self setPage:vstack(v, 14) buttons:@[ next ]];
}

/* one choice on at a time: AppKit does this only among buttons in one view, and each here is in a stack with its text */
static void only(NSView *v, NSButton *on)
{
    if ([v isKindOfClass:NSButton.class] && ((NSButton *)v).action == on.action)
        ((NSButton *)v).state = v == on ? NSControlStateValueOn : NSControlStateValueOff;
    for (NSView *s in v.subviews)
        only(s, on);
}

- (void)pickGame:(NSButton *)b
{
    self.game = (int)b.tag;
    only(self.window.contentView, b);
}

- (void)fromGame:(id)s
{
    if (self.game == RB_REMASTERED) {
        [self showChoose];
        return;
    }
    [self pickTargetValue:RB_MACOS];
    [self toDumps:nil];
}

/* ---- 2: what to build for (Remastered) ---------------------------------------------------------- */
- (void)showChoose
{
    NSButton *mac = [NSButton radioButtonWithTitle:@"Mac" target:self action:@selector(pickTarget:)];
    NSButton *ios = [NSButton radioButtonWithTitle:@"iPhone and iPad (an .ipa)" target:self action:@selector(pickTarget:)];
    NSButton *arm = [NSButton radioButtonWithTitle:@"Android, ARM (an .apk)" target:self action:@selector(pickTarget:)];
    NSButton *x86 = [NSButton radioButtonWithTitle:@"Android, x86-64 (an .apk)" target:self action:@selector(pickTarget:)];
    NSTextField *sign, *armWhat = label(@(rb_android_what(RB_ANDROID)), 12, NO), *x86What = label(@(rb_android_what(RB_ANDROID_X86)), 12, NO);
    mac.tag = RB_MACOS;
    ios.tag = RB_IOS;
    arm.tag = RB_ANDROID;
    x86.tag = RB_ANDROID_X86;
    for (NSButton *b in @[ mac, ios, arm, x86 ])
        b.state = b.tag == self.target ? NSControlStateValueOn : NSControlStateValueOff;
    for (NSTextField *t in @[ armWhat, x86What ]) {
        t.textColor = NSColor.secondaryLabelColor;
        [t.widthAnchor constraintEqualToConstant:520].active = YES;
    }
    if (self.signing) {
        sign = label([NSString stringWithFormat:@"Signed with your Xcode signing (%@), ready to install on your iPhone or iPad.", self.signing], 12, NO);
        sign.textColor = NSColor.secondaryLabelColor;
    } else {
        sign = label(@"No Xcode signing certificate with a provisioning profile was found on this Mac, so this will be an "
                     @"unsigned .ipa: you sign and install it yourself (for example with AltStore or Sideloadly).", 12, NO);
        sign.textColor = NSColor.systemRedColor;
    }
    NSButton *back = [self button:@"Back" action:@selector(backToGame:)];
    NSButton *next = [self button:@"Continue" action:@selector(toDumps:)];
    next.keyEquivalent = @"\r";
    [sign.widthAnchor constraintEqualToConstant:520].active = YES;
    [self setPage:vstack(@[
        label(@"Build " RB_PRODUCT, 20, YES),
        label(@"Top Gear Rally Remastered is Top Gear Rally's menus, with Boss Rally's engine running the races. "
              @"Choose what to build it for.", 13, NO),
        label(@"Build for:", 13, YES),
        mac, vstack(@[ ios, sign ], 4), vstack(@[ arm, armWhat ], 4), vstack(@[ x86, x86What ], 4),
    ], 12) buttons:@[ back, next ]];
}

- (void)backToGame:(id)s { [self showGame]; }

- (void)pickTargetValue:(int)t
{
    self.target = t;
    if (!self.destChosen)
        self.dest = [NSSearchPathForDirectoriesInDomains(t == RB_IOS || rb_is_android(t) ? NSDesktopDirectory : NSApplicationDirectory,
                                                         NSUserDomainMask, YES) firstObject];
}

- (void)pickTarget:(NSButton *)b
{
    [self pickTargetValue:(int)b.tag];
    only(self.window.contentView, b);
}

- (void)chooseDest:(id)s
{
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.canChooseDirectories = YES;
    p.canChooseFiles = NO;
    p.canCreateDirectories = YES;
    p.prompt = @"Choose";
    p.directoryURL = [NSURL fileURLWithPath:self.dest];
    [p beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK) {
            self.dest = p.URL.path;
            self.destChosen = YES;
            self.destLabel.stringValue = self.dest;
        }
    }];
}

/* ---- 2: the player's dump ------------------------------------------------------------------- */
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

- (void)toDumps:(id)s
{
    NSMutableArray<NSView *> *v = [NSMutableArray new];
    NSString *intro;
    int g = self.game;
    self.rows = [NSMutableDictionary new];
    if (g == RB_BOSS_RALLY)
        intro = @"The game's data is copyrighted, so the builder cannot include it. Provide a BIN/CUE image of the retail "
                @"Boss Rally CD (choose the .bin and the .cue each).";
    else if (g == RB_TOP_GEAR_RALLY)
        intro = @"The game's data is copyrighted, so the builder cannot include it. Provide a ROM of a Top Gear Rally "
                @"cartridge (.z64, .v64 or .n64): the USA's, Europe's or Japan's. The build is that cartridge's game.";
    else
        intro = @"The games' data is copyrighted, so the builder cannot include it. Provide ROMs of the Top Gear Rally (USA) "
                @"and Top Gear Rally (Japan) cartridges (.z64, .v64 or .n64), and a BIN/CUE image of the retail Boss Rally CD "
                @"(choose the .bin and the .cue each).";
    [v addObject:label(rb_needs_disc(g) && rb_needs_rom(g) ? @"Your copies of the games" : @"Your copy of the game", 20, YES)];
    [v addObject:label(intro, 13, NO)];
    if (g == RB_TOP_GEAR_RALLY)
        [v addObject:[self row:@"rom" title:@"Top Gear Rally: cartridge ROM"
                        expect:@"USA " RB_TGR_ROM_MD5 "\n              Europe " RB_TGR_EUR_MD5
                               "\n              Japan " RB_TGR_JPN_MD5]];
    else if (rb_needs_rom(g))
        [v addObject:[self row:@"rom" title:@"Top Gear Rally (USA): cartridge ROM" expect:@RB_TGR_ROM_MD5]];
    if (rb_needs_rom_jpn(g))
        [v addObject:[self row:@"romjpn" title:@"Top Gear Rally (Japan): cartridge ROM" expect:@RB_TGR_JPN_MD5]];
    if (rb_needs_disc(g)) {
        [v addObject:[self row:@"bin" title:@"Boss Rally: disc image (.bin)" expect:@RB_BR_BIN_MD5]];
        [v addObject:[self row:@"cue" title:@"Boss Rally: cue sheet (.cue)" expect:@RB_BR_CUE_MD5]];
    }
    self.destLabel = mono(self.dest);
    self.destLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [self.destLabel setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [v addObject:vstack(@[ label(@"Build into:", 13, YES),
                           hstack(@[ self.destLabel, [self button:@"Choose..." action:@selector(chooseDest:)] ]) ], 4)];
    NSButton *back = [self button:@"Back" action:@selector(backFromDumps:)];
    self.buildButton = [self button:@"Build" action:@selector(build:)];
    self.buildButton.keyEquivalent = @"\r";
    [self setPage:vstack(v, 14) buttons:@[ back, self.buildButton ]];
    /* the kept results; a file named on the command line, never checked, is checked this once */
    for (NSString *key in @[ @"rom", @"romjpn", @"bin", @"cue" ]) {
        NSString *path = [self pathFor:key];
        if (path && !self.rows[key])
            continue;
        if (path && g_state[key_index(key)] == 0)
            [self check:key path:path];
        else
            [self showRow:key];
    }
    [self updateBuildButton];
}

- (void)backFromDumps:(id)s
{
    if (self.game == RB_REMASTERED)
        [self showChoose];
    else
        [self showGame];
}

/* every dump the game needs is chosen (matching or not) */
- (BOOL)allChosen
{
    return (!rb_needs_disc(self.game) || (self.bin && self.cue)) && (!rb_needs_rom(self.game) || self.rom) &&
           (!rb_needs_rom_jpn(self.game) || self.romJpn);
}

/* the chosen dumps that do not match, by name; empty when all do */
- (NSArray<NSString *> *)mismatched
{
    NSMutableArray<NSString *> *m = [NSMutableArray new];
    if (rb_needs_rom(self.game) && !self.romOK) [m addObject:self.rom.lastPathComponent];
    if (rb_needs_rom_jpn(self.game) && !self.romJpnOK) [m addObject:self.romJpn.lastPathComponent];
    if (rb_needs_disc(self.game) && !self.binOK) [m addObject:self.bin.lastPathComponent];
    if (rb_needs_disc(self.game) && !self.cueOK) [m addObject:self.cue.lastPathComponent];
    return m;
}

- (void)updateBuildButton
{
    self.buildButton.enabled = [self allChosen] && atomic_load(&g_checks) == 0;
}

- (void)chooseFile:(NSButton *)b
{
    NSString *key = b.identifier;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.canChooseFiles = YES;
    p.canChooseDirectories = NO;
    [p beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r != NSModalResponseOK)
            return;
        [self check:key path:p.URL.path];     /* this file alone: no other row is touched */
    }];
}

- (NSString *)pathFor:(NSString *)key
{
    return [key isEqualToString:@"bin"] ? self.bin : [key isEqualToString:@"cue"] ? self.cue
         : [key isEqualToString:@"romjpn"] ? self.romJpn : self.rom;
}

/* a row's line from its kept check: never hashes anything */
- (void)showRow:(NSString *)key
{
    int i = key_index(key);
    NSTextField *row = self.rows[key];
    NSString *path = [self pathFor:key];
    rb_check c = g_res[i];
    if (g_state[i] == 2) {
        /* Remastered's rows want one cartridge each: the USA's, Japan's (the game may have changed since) */
        int want = [key isEqualToString:@"romjpn"] ? RB_JAPAN : [key isEqualToString:@"rom"] && self.game == RB_REMASTERED ? RB_USA : -1;
        if (c.ok && want >= 0 && c.region != want) {
            snprintf(c.note, sizeof c.note, "This is Top Gear Rally (%s); this one is Top Gear Rally (%s).",
                     rb_region_name(c.region), rb_region_name(want));
            c.ok = 0;
        }
        if ([key isEqualToString:@"bin"]) self.binOK = c.ok;
        if ([key isEqualToString:@"cue"]) self.cueOK = c.ok;
        if ([key isEqualToString:@"rom"]) { self.romOK = c.ok; self.romRegion = c.region; }
        if ([key isEqualToString:@"romjpn"]) self.romJpnOK = c.ok;
    }
    if (!row || !path)
        return;
    if (g_state[i] == 1) {
        row.stringValue = [NSString stringWithFormat:@"%@: checking...", path.lastPathComponent];
        row.textColor = NSColor.secondaryLabelColor;
    } else if (g_state[i] == 2) {
        NSString *verdict = c.ok ? @"✓ matches" : @"✗ does not match";
        NSString *note = c.note[0] ? [NSString stringWithFormat:@"\n%s", c.note] : @"";
        row.stringValue = [NSString stringWithFormat:@"%@\nYour file's MD5  %s  %@%@", path.lastPathComponent, c.md5, verdict, note];
        row.textColor = c.ok ? NSColor.systemGreenColor : NSColor.systemRedColor;
    }
}

- (void)check:(NSString *)key path:(NSString *)path
{
    int i = key_index(key);
    if ([key isEqualToString:@"bin"]) { self.bin = path; self.binOK = NO; }
    if ([key isEqualToString:@"cue"]) { self.cue = path; self.cueOK = NO; }
    if ([key isEqualToString:@"rom"]) { self.rom = path; self.romOK = NO; }
    if ([key isEqualToString:@"romjpn"]) { self.romJpn = path; self.romJpnOK = NO; }
    g_state[i] = 1;
    [self showRow:key];
    atomic_fetch_add(&g_checks, 1);
    [self updateBuildButton];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        rb_check cc;
        const char *p = path.fileSystemRepresentation;
        if ([key isEqualToString:@"bin"])
            rb_check_bin(p, &cc, NULL, NULL, NULL);
        else if ([key isEqualToString:@"cue"])
            rb_check_cue(p, &cc);
        else
            rb_check_rom(p, &cc, NULL, NULL, NULL);
        dispatch_async(dispatch_get_main_queue(), ^{
            atomic_fetch_sub(&g_checks, 1);
            if ([[self pathFor:key] isEqualToString:path]) {   /* (a file chosen since replaces this one's result) */
                g_res[i] = cc;
                g_state[i] = 2;
                [self showRow:key];
            }
            [self updateBuildButton];
            [self snapshot];
        });
    });
}

/* ---- 3: the build ------------------------------------------------------------------------------ */
- (void)build:(id)s
{
    NSArray<NSString *> *bad = [self mismatched];
    self.unchecked = NO;
    if (bad.count) {
        NSAlert *a = [NSAlert new];
        a.alertStyle = NSAlertStyleCritical;
        a.messageText = bad.count == 1 ? @"This file does not match. Build anyway?" : @"These files do not match. Build anyway?";
        a.informativeText = [NSString stringWithFormat:@"%@\n\nRally Builder is made for the dumps whose MD5s it lists. A file "
                                                       @"that does not match may be another version of the game, a modified "
                                                       @"copy or a bad dump: the build may fail, or the game it makes may not "
                                                       @"work properly.", [bad componentsJoinedByString:@"\n"]];
        [a addButtonWithTitle:@"Cancel"];
        [a addButtonWithTitle:@"Build Anyway"];
        [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
            if (r == NSAlertSecondButtonReturn) {
                self.unchecked = YES;
                dispatch_async(dispatch_get_main_queue(), ^{ [self buildChecked]; });   /* (after this sheet closes) */
            }
        }];
        return;
    }
    [self buildChecked];
}

- (void)buildChecked
{
    rb_job job = { 0 };
    int ours = 0;
    job.game = self.game;
    job.target = self.target;
    job.dest_dir = self.dest.fileSystemRepresentation;
    job.region = self.romRegion;
    if (rb_output_exists(&job, &ours)) {
        char out[2048];
        rb_output_path(&job, out, sizeof out);
        NSAlert *a = [NSAlert new];
        if (!ours) {
            a.messageText = [NSString stringWithFormat:@"%s already exists", rb_output_name(self.game, self.target, self.romRegion)];
            a.informativeText = [NSString stringWithFormat:@"%s was not made by Rally Builder, so it will not be replaced. Move it away or choose another folder.", out];
            [a beginSheetModalForWindow:self.window completionHandler:nil];
            return;
        }
        a.messageText = [NSString stringWithFormat:@"Replace %s?", rb_output_name(self.game, self.target, self.romRegion)];
        a.informativeText = [NSString stringWithFormat:@"An earlier build is at %s. Your saved games are kept; they live in %@, not in the build.", out,
                             self.target == RB_MACOS ? @"your Library" : @"the app's data on the device"];
        [a addButtonWithTitle:@"Replace"];
        [a addButtonWithTitle:@"Cancel"];
        [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
            if (r == NSAlertFirstButtonReturn)
                [self startBuild];
        }];
        return;
    }
    [self startBuild];
}

- (void)startBuild
{
    NSButton *cancel = [self button:@"Cancel" action:@selector(cancelBuild:)];
    self.bar = [NSProgressIndicator new];
    self.bar.indeterminate = NO;
    self.bar.minValue = 0;
    self.bar.maxValue = 100;
    [self.bar.widthAnchor constraintEqualToConstant:540].active = YES;
    self.status = label(@"Starting", 13, NO);
    [self setPage:vstack(@[ label([NSString stringWithFormat:@"Building %s for %s%s", rb_game_name(self.game),
                                                                rb_is_android(self.target) ? "" : "the ", rb_target_name(self.target)], 20, YES),
                            self.bar, self.status ], 14) buttons:@[ cancel ]];
    g_cancel = 0;
    int game = self.game, target = self.target;
    NSString *dest = self.dest, *bin = self.bin, *cue = self.cue, *rom = self.rom, *romJpn = self.romJpn;
    int region = self.romRegion, unchecked = self.unchecked;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        rb_job job = { 0 };
        char err[1024] = "", out[2048];
        job.game = game;
        job.target = target;
        job.dest_dir = dest.fileSystemRepresentation;
        job.bin = bin.fileSystemRepresentation;
        job.cue = cue.fileSystemRepresentation;
        job.rom = rom.fileSystemRepresentation;
        job.region = region;
        job.rom_jpn = romJpn.fileSystemRepresentation;
        job.unchecked = unchecked;
        int ok = rb_build(&job, progress_cb, (__bridge void *)self, &g_cancel, err, sizeof err);
        rb_output_path(&job, out, sizeof out);
        NSString *e = @(err), *o = @(out);
        dispatch_async(dispatch_get_main_queue(), ^{ [self showResult:ok error:e output:o]; });
    });
}

- (void)cancelBuild:(NSButton *)b
{
    g_cancel = 1;
    b.enabled = NO;
    self.status.stringValue = @"Stopping...";
}

/* ---- 4: the result ------------------------------------------------------------------------------ */
- (void)showResult:(int)ok error:(NSString *)err output:(NSString *)out
{
    if (ok) {
        NSButton *show = [self button:@"Show in Finder" action:@selector(reveal:)];
        NSButton *done = [self button:@"Done" action:@selector(terminate:)];
        NSString *how;
        NSArray<NSButton *> *buttons;
        show.identifier = out;
        if (self.target == RB_IOS) {
            how = self.signing ? @"It is signed with your Xcode signing. Install it on your iPhone or iPad from Xcode (Window, Devices and Simulators: "
                                 @"drag it onto the device's installed apps) or Apple Configurator."
                               : @"It is not signed: sign and install it yourself, for example with AltStore or Sideloadly.";
            show.keyEquivalent = @"\r";
            buttons = @[ done, show ];
        } else if (rb_is_android(self.target)) {
            char t[3072];
            rb_android_ready(t, sizeof t);
            how = @(t);
            show.keyEquivalent = @"\r";
            buttons = @[ done, show ];
        } else {
            NSButton *play = [self button:@"Open the Game" action:@selector(play:)];
            play.identifier = out;
            play.keyEquivalent = @"\r";
            /* what the game has beyond the original's own screens (ports/: PORT.md, README.md) */
            how = self.game == RB_BOSS_RALLY ? @"View, Enter Full Screen (Control-Command-F) fills the screen."
                : self.game == RB_REMASTERED ? @"View, Enter Full Screen (Control-Command-F) fills the screen. The options screen's "
                                               @"controller row sets each player's keys and pad buttons; Quit is on the main menu."
                                             : @"View, Enter Full Screen (Control-Command-F) fills the screen. Options, Keys and Pad "
                                               @"sets the keys and pad buttons; Escape on the main menu, or the pause menu's Exit Game, quits.";
            buttons = @[ done, show, play ];
        }
        [self setPage:vstack(@[ label([NSString stringWithFormat:@"%s is ready", rb_game_name(self.game)], 20, YES),
                                label([NSString stringWithFormat:@"The build is complete. It carries everything it needs, so your "
                                                                 @"copies of the games are no longer required to play. %@", how], 13, NO),
                                mono(out) ], 14) buttons:buttons];
    } else if (g_cancel) {
        NSButton *back = [self button:@"Back" action:@selector(toDumps:)];
        NSButton *quit = [self button:@"Quit" action:@selector(terminate:)];
        back.keyEquivalent = @"\r";
        [self setPage:vstack(@[ label(@"The build was cancelled", 20, YES),
                                label(@"Nothing was left behind in the folder.", 13, NO) ], 14) buttons:@[ quit, back ]];
    } else {
        NSButton *back = [self button:@"Back" action:@selector(toDumps:)];
        NSButton *quit = [self button:@"Quit" action:@selector(terminate:)];
        NSImageView *icon = [NSImageView imageViewWithImage:[NSImage imageNamed:NSImageNameCaution]];
        NSTextField *msg = label(err.length ? [NSString stringWithFormat:@"Error: %@", err] : @"Error: the build failed.", 13, NO);
        NSMutableArray<NSView *> *v = [NSMutableArray arrayWithArray:@[
            hstack(@[ icon, label([NSString stringWithFormat:@"%s could not be built", rb_game_name(self.game)], 20, YES) ]), msg ]];
        msg.textColor = NSColor.systemRedColor;
        [msg.widthAnchor constraintEqualToConstant:540].active = YES;
        [icon.widthAnchor constraintEqualToConstant:40].active = YES;
        [icon.heightAnchor constraintEqualToConstant:40].active = YES;
        if (self.unchecked) {
            NSTextField *why = label([NSString stringWithFormat:@"The build used files that do not match the dumps Rally Builder "
                                                                @"is made for (%@), which is the likely cause. Choose the matching "
                                                                @"dumps and build again.", [[self mismatched] componentsJoinedByString:@", "]], 13, NO);
            [why.widthAnchor constraintEqualToConstant:540].active = YES;
            [v addObject:why];
        }
        [v addObject:label(@"Nothing was left behind in the folder.", 12, NO)];
        back.keyEquivalent = @"\r";
        [self setPage:vstack(v, 14) buttons:@[ quit, back ]];
    }
}

- (void)reveal:(NSButton *)b { [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:b.identifier] ]]; }

- (void)play:(NSButton *)b
{
    [NSWorkspace.sharedWorkspace openApplicationAtURL:[NSURL fileURLWithPath:b.identifier]
                                        configuration:[NSWorkspaceOpenConfiguration configuration]
                                    completionHandler:nil];
}

- (void)terminate:(id)s { [NSApp terminate:nil]; }

@end

int main(int argc, const char **argv)
{
    (void)argc;
    (void)argv;
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        Builder *b = [Builder new];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        app.delegate = b;
        [app run];
    }
    return 0;
}

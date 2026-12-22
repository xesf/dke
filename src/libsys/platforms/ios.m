/*
 * ios.m — iOS and iPadOS backend (UIKit), built by `make ios` / `make ios-sim`.
 *
 *   entry  UIKit owns the main thread; the engine's main() (compiled as
 *          dke_main) runs on a second one, once the game files are found
 *   video  each frame becomes the contents of a layer, 4:3 in the middle
 *   input  an on-screen pad, game controllers and hardware keyboards; a tap
 *          on the picture is the mouse. Touch and controllers fill the shared
 *          pad layout (libsys/pad.c). The on-screen pad hides while a
 *          controller is connected
 *   sound  an AudioQueue drains the ring the engine pushes into
 *
 * The game is read from the app's Documents folder, which the Files app shows
 * as "Dark Earth": the game files themselves or a folder that holds them.
 */

#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <GameController/GameController.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define IOS_FILES_IMPL
#include "ios_files.h"
#include "gamma.h"
#include "envfx.h"
#include "../system.h"
#include "../common.h"
#include "../keys.h"
#include "../pad.h"
#include "../vclock.h"
#include "../audio/audio.h"

#define CASE_ACCESS  access
#define CASE_OPENDIR opendir
#include "../case_path.h"

int dke_main(int argc, char **argv);

/* ---- files --------------------------------------------------------------- */

FILE *ios_fopen(const char *path, const char *mode) {
    char buf[1024];
    return fopen(case_fix(path, buf, sizeof(buf)), mode);
}
int ios_stat(const char *path, struct stat *st) {
    char buf[1024];
    return stat(case_fix(path, buf, sizeof(buf)), st);
}
int ios_access(const char *path, int mode) {
    char buf[1024];
    return access(case_fix(path, buf, sizeof(buf)), mode);
}

/* ---- shared between UIKit and the engine thread -------------------------- */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static CALayer   *s_layer;
static atomic_int s_frame_pending;
static u32       *s_surface;
static i32        s_width = 640, s_height = 480;

static pad_t      s_touch;                  /* the on-screen pad (s_lock) */
static keys_t     s_keys;                   /* engine thread only */

#define EVENT_QUEUE 128
typedef struct { i32 kind, a, b; } ios_event_t;      /* kind: 1 key, 2 button, 3 move, 4 release all */
static ios_event_t s_ev[EVENT_QUEUE];
static i32 s_ev_head, s_ev_tail;

static void event_push(i32 kind, i32 a, i32 b) {
    pthread_mutex_lock(&s_lock);
    i32 next = (s_ev_tail + 1) % EVENT_QUEUE;
    if (next != s_ev_head) {
        s_ev[s_ev_tail].kind = kind;
        s_ev[s_ev_tail].a = a;
        s_ev[s_ev_tail].b = b;
        s_ev_tail = next;
    }
    pthread_mutex_unlock(&s_lock);
}

/* ---- hardware keyboard: HID usage to virtual key -------------------------- */

static i32 hid_vk(long u) {
    if (u >= 0x04 && u <= 0x1D) return 'A' + (i32)(u - 0x04);
    if (u >= 0x1E && u <= 0x26) return '1' + (i32)(u - 0x1E);
    if (u >= 0x3A && u <= 0x45) return 112 + (i32)(u - 0x3A);       /* F1..F12 */
    switch (u) {
        case 0x27: return '0';
        case 0x28: case 0x58: return 13;
        case 0x29: return 27;
        case 0x2A: return 8;
        case 0x2B: return 9;
        case 0x2C: return 32;
        case 0x2F: return 219;
        case 0x30: return 221;
        case 0x35: return 192;
        case 0x4B: return 33;
        case 0x4E: return 34;
        case 0x4F: return 39;
        case 0x50: return 37;
        case 0x51: return 40;
        case 0x52: return 38;
        case 0xE0: case 0xE4: return 17;
        case 0xE1: case 0xE5: return 16;
        case 0xE2: case 0xE6: return 18;
        default: return 0;
    }
}

/* ---- the game view -------------------------------------------------------- */

typedef struct { CGRect r; int button; const char *label; } touch_button_t;

@interface DkeGameView : UIView
- (void)drawPad;
@end

/* The pad's drawing, over the picture; touches fall through to the game view. */
@interface DkePadView : UIView
@end
@implementation DkePadView
- (void)drawRect:(CGRect)rect { (void)rect; [(DkeGameView *)self.superview drawPad]; }
@end

@implementation DkeGameView {
    touch_button_t _b[10];
    int            _nb;
    CGRect         _stick, _picture;
    UITouch       *_stickTouch, *_pointer;
    NSMapTable<UITouch *, NSNumber *> *_held;       /* touch -> button index */
    BOOL           _padHidden;
    DkePadView    *_pad;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.multipleTouchEnabled = YES;
        self.backgroundColor = UIColor.blackColor;
        _held = [NSMapTable strongToStrongObjectsMapTable];
        s_layer = [CALayer layer];
        [self.layer addSublayer:s_layer];
        _pad = [DkePadView new];
        _pad.opaque = NO;
        _pad.backgroundColor = UIColor.clearColor;
        _pad.userInteractionEnabled = NO;
        [self addSubview:_pad];
        NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
        [nc addObserver:self selector:@selector(controllersChanged) name:GCControllerDidConnectNotification object:nil];
        [nc addObserver:self selector:@selector(controllersChanged) name:GCControllerDidDisconnectNotification object:nil];
        [self controllersChanged];
    }
    return self;
}

- (BOOL)canBecomeFirstResponder { return YES; }

- (void)controllersChanged {
    _padHidden = NO;
#if !TARGET_OS_SIMULATOR                /* the simulator always reports a controller */
    for (GCController *c in GCController.controllers) if (c.extendedGamepad) _padHidden = YES;
#endif
    [_held removeAllObjects];
    _stickTouch = nil;
    [self publish];
    [self setNeedsLayout];
}

/* The picture fills the height, 4:3. The pad sits on the bars beside it, or
 * over its lower corners where the screen is squarer (iPad). */
- (void)layoutSubviews {
    [super layoutSubviews];
    CGSize s = self.bounds.size;
    CGFloat h = MIN(s.height, s.width * 3 / 4), w = h * 4 / 3;
    UIEdgeInsets safe = self.safeAreaInsets;
    CGFloat u = MIN(MIN(s.width, s.height) / 6.5, 80);          /* a button */
    CGFloat l = MAX(safe.left, u * 0.25), r = s.width - MAX(safe.right, u * 0.25);
    CGFloat t = MAX(safe.top, u * 0.2), b = s.height - MAX(safe.bottom, u * 0.2);

    _picture = CGRectMake((s.width - w) / 2, (s.height - h) / 2, w, h);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    s_layer.frame = _picture;
    [CATransaction commit];

    _stick = CGRectMake(l, b - u * 2.3, u * 2.3, u * 2.3);
    _nb = 0;
#define ADD(x, y, bw, bh, id, text) _b[_nb++] = (touch_button_t){ CGRectMake(x, y, bw, bh), id, text }
    ADD(r - u * 1.65, b - u * 1.0,  u * 0.95, u * 0.95, PAD_SOUTH, "A");
    ADD(r - u * 0.95, b - u * 1.75, u * 0.95, u * 0.95, PAD_EAST,  "B");
    ADD(r - u * 2.35, b - u * 1.75, u * 0.95, u * 0.95, PAD_WEST,  "X");
    ADD(r - u * 1.65, b - u * 2.5,  u * 0.95, u * 0.95, PAD_NORTH, "Y");
    ADD(l,            t + u * 0.75, u * 1.3,  u * 0.65, PAD_L2, "Run");
    ADD(r - u * 1.3,  t + u * 0.75, u * 1.3,  u * 0.65, PAD_R2, "Attack");
    ADD(l,            t,            u * 0.9,  u * 0.55, PAD_L1, "1-4");
    ADD(r - u * 0.9,  t,            u * 0.9,  u * 0.55, PAD_R1, "5-8");
    ADD(l + u * 1.05, t,            u * 0.9,  u * 0.55, PAD_SELECT, "Pause");
    ADD(r - u * 1.95, t,            u * 0.9,  u * 0.55, PAD_START, "Menu");
#undef ADD
    _pad.frame = self.bounds;
    [_pad setNeedsDisplay];
}

- (void)drawPad {
    if (_padHidden) return;
    CGContextRef c = UIGraphicsGetCurrentContext();
    CGFloat u = _b[0].r.size.width;
    NSDictionary *font = @{ NSFontAttributeName: [UIFont boldSystemFontOfSize:MAX(11, u * 0.24)],
                            NSForegroundColorAttributeName: [UIColor colorWithWhite:1 alpha:0.75] };
    CGContextSetFillColorWithColor(c, [UIColor colorWithWhite:0 alpha:0.25].CGColor);
    CGContextSetStrokeColorWithColor(c, [UIColor colorWithWhite:1 alpha:0.45].CGColor);
    CGContextSetLineWidth(c, 2);
    CGContextFillEllipseInRect(c, _stick);
    CGContextStrokeEllipseInRect(c, _stick);
    for (int i = 0; i < _nb; i++) {
        NSString *text = @(_b[i].label);
        CGSize ts = [text sizeWithAttributes:font];
        UIBezierPath *p = [UIBezierPath bezierPathWithRoundedRect:_b[i].r cornerRadius:_b[i].r.size.height / 2];
        /* drawing the text sets the fill colour */
        CGContextSetFillColorWithColor(c, [UIColor colorWithWhite:0 alpha:0.25].CGColor);
        CGContextAddPath(c, p.CGPath);
        CGContextDrawPath(c, kCGPathFillStroke);
        [text drawAtPoint:CGPointMake(CGRectGetMidX(_b[i].r) - ts.width / 2, CGRectGetMidY(_b[i].r) - ts.height / 2)
           withAttributes:font];
    }
}

/* What the fingers hold, for the engine thread. */
- (void)publish {
    pad_t p;
    memset(&p, 0, sizeof(p));
    for (NSNumber *i in _held.objectEnumerator) p.b[_b[i.intValue].button] = 1;
    if (_stickTouch) {
        CGPoint at = [_stickTouch locationInView:self];
        CGFloat r = _stick.size.width / 2;
        p.lx = (float)MAX(-1.0, MIN(1.0, (at.x - CGRectGetMidX(_stick)) / r));
        p.ly = (float)MAX(-1.0, MIN(1.0, (at.y - CGRectGetMidY(_stick)) / r));
    }
    pthread_mutex_lock(&s_lock);
    s_touch = p;
    pthread_mutex_unlock(&s_lock);
}

- (void)movePointer:(UITouch *)t {
    CGPoint at = [t locationInView:self];
    CGFloat x = (at.x - _picture.origin.x) * s_width / _picture.size.width;
    CGFloat y = (at.y - _picture.origin.y) * s_height / _picture.size.height;
    event_push(3, (i32)MAX(0, MIN(s_width - 1, x)), (i32)MAX(0, MIN(s_height - 1, y)));
}

- (int)buttonAt:(CGPoint)at {
    for (int i = 0; i < _nb; i++)
        if (CGRectContainsPoint(CGRectInset(_b[i].r, -6, -6), at)) return i;
    return -1;
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    for (UITouch *t in touches) {
        CGPoint at = [t locationInView:self];
        int b = _padHidden ? -1 : [self buttonAt:at];
        if (b >= 0) [_held setObject:@(b) forKey:t];
        else if (!_padHidden && !_stickTouch && CGRectContainsPoint(CGRectInset(_stick, -20, -20), at)) _stickTouch = t;
        else if (!_pointer) { _pointer = t; [self movePointer:t]; event_push(2, 0, 1); }
    }
    [self publish];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    for (UITouch *t in touches) {
        if (t == _pointer) [self movePointer:t];
        else if ([_held objectForKey:t]) {          /* a thumb sliding between buttons */
            int b = [self buttonAt:[t locationInView:self]];
            if (b >= 0) [_held setObject:@(b) forKey:t];
        }
    }
    [self publish];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    for (UITouch *t in touches) {
        if (t == _pointer) { _pointer = nil; event_push(2, 0, 0); }
        if (t == _stickTouch) _stickTouch = nil;
        [_held removeObjectForKey:t];
    }
    [self publish];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self touchesEnded:touches withEvent:event]; }

- (BOOL)presses:(NSSet<UIPress *> *)presses down:(i32)down {
    BOOL used = NO;
    for (UIPress *p in presses) {
        i32 vk = p.key ? hid_vk((long)p.key.keyCode) : 0;
        if (vk) { event_push(1, vk, down); used = YES; }
    }
    return used;
}
- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (![self presses:presses down:1]) [super pressesBegan:presses withEvent:event];
}
- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event {
    if (![self presses:presses down:0]) [super pressesEnded:presses withEvent:event];
}
- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event { [self pressesEnded:presses withEvent:event]; }

@end

/* ---- finding the game and starting it ------------------------------------- */

static NSString *documents_dir(void) {
    return NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
}

static BOOL has_game(NSString *dir) {
    for (NSString *name in [NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil])
        if ([name caseInsensitiveCompare:@"DATAS"] == NSOrderedSame) return YES;
    return NO;
}

/* Documents itself, or the first folder in it that holds DATAS. */
static NSString *game_dir(void) {
    NSString *doc = documents_dir();
    if (has_game(doc)) return doc;
    for (NSString *name in [[NSFileManager.defaultManager contentsOfDirectoryAtPath:doc error:nil]
                               sortedArrayUsingSelector:@selector(compare:)]) {
        NSString *dir = [doc stringByAppendingPathComponent:name];
        if (has_game(dir)) return dir;
    }
    return nil;
}

static void *engine_thread(void *arg) {
    static char *argv[] = { "dke", NULL };
    (void)arg;
    pthread_setname_np("dke engine");
    dke_main(1, argv);
    exit(0);
    return NULL;
}

@interface DkeViewController : UIViewController
@end

@implementation DkeViewController {
    BOOL _started;
}
- (void)loadView { self.view = [[DkeGameView alloc] initWithFrame:CGRectZero]; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    [self.view becomeFirstResponder];
    [self startGame];
}

- (void)startGame {
    if (_started) return;
    NSString *dir = game_dir();
    if (dir) {
        chdir(dir.fileSystemRepresentation);
        pthread_attr_t attr;
        pthread_t t;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);      /* as on the desktop */
        _started = pthread_create(&t, &attr, engine_thread, NULL) == 0;
        return;
    }
    /* An empty folder does not show in the Files app: leave a note in it. */
    [@"Copy the folder of your installed copy of Dark Earth here.\n"
        writeToFile:[documents_dir() stringByAppendingPathComponent:@"Put the game here.txt"]
         atomically:YES encoding:NSUTF8StringEncoding error:nil];
    UIAlertController *a = [UIAlertController
        alertControllerWithTitle:@"Game files needed"
                         message:@"In the Files app, copy the folder of your installed copy of Dark Earth to "
                                  "On My iPhone (or iPad) › Dark Earth. Then come back here."
                  preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"Look again" style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *x) { (void)x; [self startGame]; }]];
    [self presentViewController:a animated:YES completion:nil];
}
@end

/* ---- app ------------------------------------------------------------------ */

static AudioQueueRef s_queue;

@interface DkeAppDelegate : UIResponder <UIApplicationDelegate>
@end
@implementation DkeAppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)options;
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryAmbient error:nil];
    [AVAudioSession.sharedInstance setActive:YES error:nil];
    app.idleTimerDisabled = YES;                    /* long scenes need no touch */
    return YES;
}
@end

/* Named in Info.plist (UIApplicationSceneManifest): current iOS versions stop
 * an app that opens its window without a scene. */
@interface DkeSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end
@implementation DkeSceneDelegate
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    (void)session; (void)options;
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = [DkeViewController new];
    [self.window makeKeyAndVisible];
}
- (void)sceneWillResignActive:(UIScene *)scene {
    (void)scene;
    event_push(4, 0, 0);
    if (s_queue) AudioQueuePause(s_queue);
}
- (void)sceneDidBecomeActive:(UIScene *)scene {
    (void)scene;
    [AVAudioSession.sharedInstance setActive:YES error:nil];
    if (s_queue) AudioQueueStart(s_queue, NULL);
}
@end

int main(int argc, char *argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([DkeAppDelegate class]));
    }
}

/* ---- system --------------------------------------------------------------- */

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    system->quit = false;
    system->width = s_width = width;
    system->height = s_height = height;
    system->bpp = (i16)bpp;
    s_surface = (u32 *)calloc((size_t)width * height, sizeof(u32));
    return s_surface != NULL;
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    return (u32)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000u);
}

void ls_delay(u32 ms) {
    if (vclock_active()) { vclock_advance(ms); return; }
    usleep(ms * 1000);
}

void ls_set_title(system_t *system, c8 *title) { (void)system; (void)title; }

void ls_release(system_t *system) {
    (void)system;
    free(s_surface);
    s_surface = NULL;
}

static void controller_read(pad_t *p) {
    GCExtendedGamepad *g = nil;
    for (GCController *c in GCController.controllers) if ((g = c.extendedGamepad)) break;
    if (!g) return;
    p->b[PAD_SOUTH] |= g.buttonA.pressed;
    p->b[PAD_EAST]  |= g.buttonB.pressed;
    p->b[PAD_WEST]  |= g.buttonX.pressed;
    p->b[PAD_NORTH] |= g.buttonY.pressed;
    p->b[PAD_L1]    |= g.leftShoulder.pressed;
    p->b[PAD_R1]    |= g.rightShoulder.pressed;
    p->b[PAD_L2]    |= g.leftTrigger.value > 0.5f;
    p->b[PAD_R2]    |= g.rightTrigger.value > 0.5f;
    p->b[PAD_L3]    |= g.leftThumbstickButton.pressed;
    p->b[PAD_R3]    |= g.rightThumbstickButton.pressed;
    p->b[PAD_START]  |= g.buttonMenu.pressed;
    p->b[PAD_SELECT] |= g.buttonOptions.pressed;
    p->b[PAD_UP]    |= g.dpad.up.pressed;
    p->b[PAD_DOWN]  |= g.dpad.down.pressed;
    p->b[PAD_LEFT]  |= g.dpad.left.pressed;
    p->b[PAD_RIGHT] |= g.dpad.right.pressed;
    if (p->lx == 0 && p->ly == 0) { p->lx = g.leftThumbstick.xAxis.value; p->ly = -g.leftThumbstick.yAxis.value; }
    p->rx = g.rightThumbstick.xAxis.value;
    p->ry = -g.rightThumbstick.yAxis.value;
}

void ls_update_events(system_t *system) {
    @autoreleasepool {
        ios_event_t ev[EVENT_QUEUE];
        i32 n = 0;
        pad_t p;
        keys_frame(system, &s_keys);
        pthread_mutex_lock(&s_lock);
        while (s_ev_head != s_ev_tail) { ev[n++] = s_ev[s_ev_head]; s_ev_head = (s_ev_head + 1) % EVENT_QUEUE; }
        p = s_touch;
        pthread_mutex_unlock(&s_lock);
        for (i32 i = 0; i < n; i++)
            switch (ev[i].kind) {
                case 1: keys_event(system, &s_keys, ev[i].a, ev[i].b); break;
                case 2: keys_mouse(system, &s_keys, ev[i].a, ev[i].b); break;
                case 3: system->motion_x = ev[i].a; system->motion_y = ev[i].b; break;
                case 4: keys_release_all(system, &s_keys); break;
            }
        controller_read(&p);
        pad_update(system, &p, ls_tick());
    }
}

/* ---- video ---------------------------------------------------------------- */

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!s_surface || !front_buffer) return;
    i32 n = system->width * system->height;
    memcpy(s_surface, front_buffer, (size_t)n * sizeof(u32));
    envfx_apply_pixels(s_surface, n);
    gamma_apply_pixels(s_surface, n);
}

void ls_flip(system_t *system) {
    /* The main thread still has the last frame: skip this one. */
    if (!s_surface || atomic_exchange(&s_frame_pending, 1)) return;
    i32 w = system->width, h = system->height;
    CFDataRef data = CFDataCreate(NULL, (const UInt8 *)s_surface, (CFIndex)w * h * 4);
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGImageRef image = CGImageCreate((size_t)w, (size_t)h, 8, 32, (size_t)w * 4, rgb,
                                     (CGBitmapInfo)kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big,
                                     provider, NULL, true, kCGRenderingIntentDefault);
    CGColorSpaceRelease(rgb);
    CGDataProviderRelease(provider);
    CFRelease(data);
    dispatch_async(dispatch_get_main_queue(), ^{
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        s_layer.contents = (__bridge id)image;
        [CATransaction commit];
        CGImageRelease(image);
        atomic_store(&s_frame_pending, 0);
    });
}

/* ---- audio ---------------------------------------------------------------- */

#define RING_BYTES    (1 << 18)
#define AUDIO_BUFFERS 3
#define AUDIO_FRAMES  512
static u8         s_ring[RING_BYTES];
static atomic_int s_r, s_w;                 /* one writer (engine), one reader (queue) */

static int ring_used(void) { return (atomic_load(&s_w) - atomic_load(&s_r) + RING_BYTES) % RING_BYTES; }

static void audio_fill(void *user, AudioQueueRef q, AudioQueueBufferRef b) {
    (void)user;
    int need = (int)b->mAudioDataBytesCapacity, have = ring_used(), take = have < need ? have : need;
    int r = atomic_load(&s_r), first = RING_BYTES - r < take ? RING_BYTES - r : take;
    memcpy(b->mAudioData, s_ring + r, (size_t)first);
    memcpy((u8 *)b->mAudioData + first, s_ring, (size_t)(take - first));
    atomic_store(&s_r, (r + take) % RING_BYTES);
    memset((u8 *)b->mAudioData + take, 0, (size_t)(need - take));
    b->mAudioDataByteSize = (UInt32)need;
    AudioQueueEnqueueBuffer(q, b, 0, NULL);
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    if (s_queue) return true;
    AudioStreamBasicDescription f;
    memset(&f, 0, sizeof(f));
    f.mSampleRate = sample_rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kLinearPCMFormatFlagIsPacked | kLinearPCMFormatFlagIsSignedInteger;
    f.mChannelsPerFrame = (UInt32)channels;
    f.mBitsPerChannel = (UInt32)bit_depth;
    f.mBytesPerFrame = f.mBytesPerPacket = (UInt32)(channels * bit_depth / 8);
    f.mFramesPerPacket = 1;
    if (AudioQueueNewOutput(&f, audio_fill, NULL, NULL, NULL, 0, &s_queue) != noErr) {
        print("audio: AudioQueue failed, no sound\n");
        s_queue = NULL;
        return true;                        /* the game runs silent */
    }
    for (int i = 0; i < AUDIO_BUFFERS; i++) {
        AudioQueueBufferRef b;
        if (AudioQueueAllocateBuffer(s_queue, AUDIO_FRAMES * f.mBytesPerFrame, &b) == noErr) audio_fill(NULL, s_queue, b);
    }
    AudioQueueStart(s_queue, NULL);
    return true;
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (!s_queue) return bytes;
    if (!pcm || bytes <= 0) return 0;
    int room = (RING_BYTES - 1 - ring_used()) & ~3;
    if (bytes > room) bytes = room;
    int w = atomic_load(&s_w), first = RING_BYTES - w < bytes ? RING_BYTES - w : bytes;
    memcpy(s_ring + w, pcm, (size_t)first);
    memcpy(s_ring, (const u8 *)pcm + first, (size_t)(bytes - first));
    atomic_store(&s_w, (w + bytes) % RING_BYTES);
    return bytes;
}

i32 ls_platform_audio_queued(void) { return s_queue ? ring_used() : -1; }

void ls_platform_audio_close(void) {
    if (!s_queue) return;
    AudioQueueStop(s_queue, true);
    AudioQueueDispose(s_queue, true);
    s_queue = NULL;
}

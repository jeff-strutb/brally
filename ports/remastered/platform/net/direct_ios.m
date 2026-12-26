/* direct_ios.m: iPhones and iPads that share no network reach each other by Wi-Fi all the same, over the system's own
 * link between two devices, the one that AirDrop uses. Only Apple's devices have it.
 *
 * The host offers a service of this game's; who looks for games finds it and opens a connection of packets to it. Where
 * both are in one network as well, the system may take that way instead. Only the Network framework gets at this link.
 *
 * Everything here belongs to one queue, s_line. */
#import <Foundation/Foundation.h>
#include <Network/Network.h>
#include <string.h>

#include "direct_ios.h"
#include "near.h"

#define SERVICE "_tgremastered._udp"      /* (Info.plist names it too) */
#define AGAIN_MS 1000                   /* what has failed is tried again after so long */
enum { FRIENDS = 12, WIFI = 0x800000 };

/* a device at the other end */
@interface RmFriend : NSObject
@property int number;                   /* its link's, 0 while there is none */
@property nw_connection_t connection;
@property nw_endpoint_t end;            /* for who looks: its service */
@property NSString *name;               /* and the service's name; nil: it has come to us */
@property BOOL there;                   /* the service is offered */
@end
@implementation RmFriend
@end

static dispatch_queue_t s_line;
static NSMutableArray<RmFriend *> *s_friends;
static nw_listener_t s_listener;
static nw_browser_t s_browser;
static int s_mode;
static unsigned s_turn;                 /* goes up with each mode: what was begun before is void */

static void offer(void);
static void look(void);
static void connect_to(RmFriend *f);

static nw_parameters_t parameters(void)
{
    nw_parameters_t p = nw_parameters_create_secure_udp(NW_PARAMETERS_DISABLE_PROTOCOL, NW_PARAMETERS_DEFAULT_CONFIGURATION);
    nw_parameters_set_include_peer_to_peer(p, true);
    nw_parameters_set_service_class(p, nw_service_class_interactive_voice);     /* what cannot wait */
    return p;
}

/* after ms, if the mode has not changed until then */
static void later(int64_t ms, void (^what)(void))
{
    unsigned turn = s_turn;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, ms * (int64_t)NSEC_PER_MSEC), s_line, ^{
        if (turn == s_turn)
            what();
    });
}

/* ---- the connections ---- */
static void disconnect(RmFriend *f)
{
    nw_connection_t c = f.connection;
    f.connection = nil;
    if (f.number)
        near_link_down(f.number);
    f.number = 0;
    if (c)
        nw_connection_cancel(c);
    if (!f.name)
        [s_friends removeObject:f];
}

/* The side that looks makes a connection anew. */
static void lost(RmFriend *f)
{
    disconnect(f);
    later(AGAIN_MS, ^{
        if (s_mode == RM_NEAR_SEARCH && f.there && !f.connection)
            connect_to(f);
    });
}

static void hear(RmFriend *f, nw_connection_t c)
{
    nw_connection_receive_message(c, ^(dispatch_data_t content, nw_content_context_t context, bool complete, nw_error_t error) {
        (void)context;
        (void)complete;
        if (f.connection != c)
            return;
        if (content) {
            const void *p;
            size_t n;
            dispatch_data_t whole = dispatch_data_create_map(content, &p, &n);
            if (n <= RM_NEAR_MAX)
                near_packet_in(f.number, p, (int)n);
            (void)whole;
        }
        if (!error)
            hear(f, c);
    });
}

static void begin(RmFriend *f, nw_connection_t c)
{
    f.connection = c;
    nw_connection_set_queue(c, s_line);
    nw_connection_set_state_changed_handler(c, ^(nw_connection_state_t state, nw_error_t error) {
        (void)error;
        if (f.connection != c)
            return;
        if (state == nw_connection_state_ready && !f.number) {
            f.number = near_link_up(NEAR_WIFI);
            if (f.number)
                hear(f, c);
            else
                lost(f);
        } else if (state == nw_connection_state_failed) {
            lost(f);
        }
    });
    nw_connection_start(c);
}

static void connect_to(RmFriend *f) { begin(f, nw_connection_create(f.end, parameters())); }

/* ---- the host ---- */
static void offer(void)
{
    nw_listener_t l = nw_listener_create(parameters());
    char name[32];
    if (!l) {
        later(AGAIN_MS, ^{ offer(); });
        return;
    }
    s_listener = l;
    snprintf(name, sizeof name, "game-%08x", arc4random());     /* (not the device's own name: that may be its owner's) */
    nw_listener_set_queue(l, s_line);
    nw_listener_set_advertise_descriptor(l, nw_advertise_descriptor_create_bonjour_service(name, SERVICE, NULL));
    nw_listener_set_new_connection_handler(l, ^(nw_connection_t c) {
        RmFriend *f;
        if (s_listener != l || s_friends.count >= FRIENDS) {
            nw_connection_cancel(c);
            return;
        }
        f = [RmFriend new];
        [s_friends addObject:f];
        begin(f, c);
    });
    nw_listener_set_state_changed_handler(l, ^(nw_listener_state_t state, nw_error_t error) {
        (void)error;
        if (s_listener != l || state != nw_listener_state_failed)
            return;
        s_listener = nil;               /* as after the app was held up */
        nw_listener_cancel(l);
        later(AGAIN_MS, ^{ offer(); });
    });
    nw_listener_start(l);
}

/* ---- the others ---- */
static void found(nw_browse_result_t was, nw_browse_result_t is)
{
    nw_endpoint_t end = nw_browse_result_copy_endpoint(is ? is : was);
    const char *c = nw_endpoint_get_bonjour_service_name(end);
    NSString *name = c ? [NSString stringWithUTF8String:c] : nil;
    RmFriend *f = nil;
    if (!name)
        return;
    for (RmFriend *k in s_friends)
        if ([k.name isEqualToString:name])
            f = k;
    if (!is) {
        f.there = NO;                   /* (a connection that goes on working is kept) */
        if (f && !f.connection)
            [s_friends removeObject:f];
        return;
    }
    if (!f) {
        if (s_friends.count >= FRIENDS)
            return;
        f = [RmFriend new];
        f.name = name;
        [s_friends addObject:f];
    }
    f.end = end;
    f.there = YES;
    if (!f.connection)
        connect_to(f);
}

static void look(void)
{
    nw_browser_t b = nw_browser_create(nw_browse_descriptor_create_bonjour_service(SERVICE, NULL), parameters());
    s_browser = b;
    nw_browser_set_queue(b, s_line);
    nw_browser_set_browse_results_changed_handler(b, ^(nw_browse_result_t was, nw_browse_result_t is, bool complete) {
        (void)complete;
        if (s_browser == b)
            found(was, is);
    });
    nw_browser_set_state_changed_handler(b, ^(nw_browser_state_t state, nw_error_t error) {
        (void)error;
        if (s_browser != b || state != nw_browser_state_failed)
            return;
        s_browser = nil;
        nw_browser_cancel(b);
        later(AGAIN_MS, ^{ look(); });
    });
    nw_browser_start(b);
}

/* ---- for near_ios.m, from the game's thread ---- */
static void change(int mode)
{
    s_turn++;
    s_mode = mode;
    if (mode != RM_NEAR_HOST && s_listener) {
        nw_listener_cancel(s_listener);
        s_listener = nil;
    }
    if (mode != RM_NEAR_SEARCH && s_browser) {
        nw_browser_cancel(s_browser);
        s_browser = nil;
    }
    for (RmFriend *f in s_friends.copy) {       /* the links stay, but no more are made */
        f.there = NO;
        if (!f.number && f.name) {
            disconnect(f);
            [s_friends removeObject:f];
        }
    }
    if (mode == RM_NEAR_HOST && !s_listener)
        offer();
    else if (mode == RM_NEAR_SEARCH && !s_browser)
        look();
    else if (mode == RM_NEAR_OFF)
        later(NEAR_LINGER_MS, ^{
            for (RmFriend *f in s_friends.copy)
                disconnect(f);
            [s_friends removeAllObjects];
        });
}

void direct_set(int mode)
{
    if (!s_line) {
        s_line = dispatch_queue_create("direct", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,
                                                                                         QOS_CLASS_USER_INTERACTIVE, 0));
        s_friends = [NSMutableArray array];
    }
    dispatch_async(s_line, ^{ change(mode); });
}

static RmFriend *friend_of(int link)
{
    for (RmFriend *f in s_friends)
        if (f.number == link)
            return f;
    return nil;
}

int direct_wake(int link)
{
    if (!(link & WIFI))
        return 0;
    dispatch_async(s_line, ^{
        RmFriend *f = friend_of(link);
        uint8_t frame[NEAR_FRAME];
        int n;
        while (f.connection && (n = near_link_out(link, frame, 0)) > 2)         /* (its length is not needed here) */
            nw_connection_send(f.connection, dispatch_data_create(frame + 2, (size_t)n - 2, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT),
                               NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT, true, NW_CONNECTION_SEND_IDEMPOTENT_CONTENT);
    });
    return 1;
}

int direct_drop(int link)
{
    if (!(link & WIFI))
        return 0;
    dispatch_async(s_line, ^{
        RmFriend *f = friend_of(link);
        if (f)
            lost(f);
    });
    return 1;
}

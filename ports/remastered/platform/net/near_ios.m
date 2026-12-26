/* near_ios.m: the radio's half of near.c on the iPhone and the iPad, with CoreBluetooth. (Wi-Fi is direct_ios.m.)
 *
 * The host is a Bluetooth peripheral. It listens on an L2CAP channel, whose number the system chooses, and advertises a
 * service in which that number can be read. The others are centrals: they look for the service, connect, read the
 * number and open the channel.
 *
 * All of it is on the main thread, where UIKit is and the game is not. The system's own question whether the app may
 * use Bluetooth comes with the first manager that is made.
 */
#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>

#include "direct_ios.h"
#include "near.h"

#define CONNECT_S   8.0                 /* CoreBluetooth itself tries for ever */
#define AGAIN_S     2.0                 /* after which a host that could not be linked to is tried again */

static CBUUID *service_id(void) { return [CBUUID UUIDWithString:@NEAR_SERVICE]; }
static CBUUID *psm_id(void)     { return [CBUUID UUIDWithString:@NEAR_PSM]; }

@interface RmLink : NSObject
@property int number;
@property CBL2CAPChannel *channel;
@property CBPeripheral *host;           /* nil: this phone is the host */
@property NSMutableData *rest;          /* of a frame that did not go out whole */
@end
@implementation RmLink
@end

@interface RmNear : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate, CBPeripheralManagerDelegate, NSStreamDelegate>
@end

@implementation RmNear {
    int _mode, _alone;
    unsigned _turn;                                     /* goes up with each mode */
    CBCentralManager *_central;
    CBPeripheralManager *_peripheral;
    CBL2CAPPSM _psm;                                    /* 0: does not listen yet */
    BOOL _listed;                                       /* the service is there */
    NSMutableArray<RmLink *> *_links;
    NSMutableDictionary<NSUUID *, CBPeripheral *> *_trying;
    NSMutableDictionary<NSUUID *, NSDate *> *_failed;
}

- (instancetype)init
{
    if ((self = [super init])) {
        _links = [NSMutableArray array];
        _trying = [NSMutableDictionary dictionary];
        _failed = [NSMutableDictionary dictionary];
    }
    return self;
}

/* ---- what the game wants ---- */
- (void)set:(int)mode alone:(int)alone
{
    unsigned turn = ++_turn;
    _mode = mode;
    _alone = alone;
    if (mode != RM_NEAR_SEARCH) {
        if (_central.state == CBManagerStatePoweredOn)
            [_central stopScan];
        for (CBPeripheral *p in _trying.allValues)
            [self giveUp:p];
    }
    if (mode != RM_NEAR_HOST && _peripheral.state == CBManagerStatePoweredOn)
        [_peripheral stopAdvertising];

    if (mode == RM_NEAR_HOST) {
        if (!_peripheral)
            _peripheral = [[CBPeripheralManager alloc] initWithDelegate:self queue:nil
                options:@{ CBPeripheralManagerOptionShowPowerAlertKey: @(alone != 0) }];
        else
            [self advertise];
    } else if (mode == RM_NEAR_SEARCH) {
        [_failed removeAllObjects];
        if (!_central)
            _central = [[CBCentralManager alloc] initWithDelegate:self queue:nil
                options:@{ CBCentralManagerOptionShowPowerAlertKey: @(alone != 0) }];
        else
            [self search];
    } else if (mode == RM_NEAR_OFF) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NEAR_LINGER_MS * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            if (self->_turn == turn)
                [self end];
        });
    }
}

- (void)end
{
    [self closeWhere:^(RmLink *l) { (void)l; return YES; }];
    if (_peripheral.state == CBManagerStatePoweredOn) {
        [_peripheral removeAllServices];
        if (_psm)
            [_peripheral unpublishL2CAPChannel:_psm];
    }
    _peripheral.delegate = nil;
    _central.delegate = nil;
    _peripheral = nil;
    _central = nil;
    _psm = 0;
    _listed = NO;
}

/* ---- the host ---- */
/* The next step towards being found; each one's answer comes back here. */
- (void)advertise
{
    if (_mode != RM_NEAR_HOST || _peripheral.state != CBManagerStatePoweredOn)
        return;
    if (!_psm)
        [_peripheral publishL2CAPChannelWithEncryption:NO];         /* (with it the phones would have to be paired) */
    else if (_listed && !_peripheral.isAdvertising)
        [_peripheral startAdvertising:@{ CBAdvertisementDataServiceUUIDsKey: @[ service_id() ] }];
}

- (void)peripheralManagerDidUpdateState:(CBPeripheralManager *)m
{
    if (m.state == CBManagerStatePoweredOn) {
        [self advertise];
        return;
    }
    _psm = 0;                           /* the system has forgotten all of it */
    _listed = NO;
    [self closeWhere:^(RmLink *l) { return (BOOL)(l.host == nil); }];
}

- (void)peripheralManager:(CBPeripheralManager *)m didPublishL2CAPChannel:(CBL2CAPPSM)psm error:(NSError *)error
{
    uint8_t number[2] = { (uint8_t)psm, (uint8_t)(psm >> 8) };
    CBMutableService *s;
    if (error) {
        NSLog(@"near: no channel: %@", error);
        return;
    }
    _psm = psm;
    s = [[CBMutableService alloc] initWithType:service_id() primary:YES];
    s.characteristics = @[ [[CBMutableCharacteristic alloc] initWithType:psm_id()
                                properties:CBCharacteristicPropertyRead value:[NSData dataWithBytes:number length:2]
                                permissions:CBAttributePermissionsReadable] ];
    [m addService:s];
}

- (void)peripheralManager:(CBPeripheralManager *)m didAddService:(CBService *)s error:(NSError *)error
{
    (void)m;
    (void)s;
    if (error)
        NSLog(@"near: no service: %@", error);
    _listed = error == nil;
    [self advertise];
}

- (void)peripheralManagerDidStartAdvertising:(CBPeripheralManager *)m error:(NSError *)error
{
    (void)m;
    if (error)
        NSLog(@"near: cannot be found: %@", error);
}

- (void)peripheralManager:(CBPeripheralManager *)m didOpenL2CAPChannel:(CBL2CAPChannel *)channel error:(NSError *)error
{
    if (error || !channel)
        return;
    if ([channel.peer isKindOfClass:CBCentral.class])
        [m setDesiredConnectionLatency:CBPeripheralManagerConnectionLatencyLow forCentral:(CBCentral *)channel.peer];
    [self open:channel host:nil];
}

/* ---- the others ---- */
- (void)search
{
    if (_mode == RM_NEAR_SEARCH && _central.state == CBManagerStatePoweredOn)     /* again and again: see _failed */
        [_central scanForPeripheralsWithServices:@[ service_id() ]
                                         options:@{ CBCentralManagerScanOptionAllowDuplicatesKey: @YES }];
}

- (void)centralManagerDidUpdateState:(CBCentralManager *)m
{
    if (m.state == CBManagerStatePoweredOn) {
        [self search];
        return;
    }
    [_trying removeAllObjects];
    [self closeWhere:^(RmLink *l) { return (BOOL)(l.host != nil); }];
}

- (RmLink *)linkTo:(CBPeripheral *)p
{
    for (RmLink *l in _links)
        if ([l.host.identifier isEqual:p.identifier])
            return l;
    return nil;
}

- (void)giveUp:(CBPeripheral *)p
{
    [_trying removeObjectForKey:p.identifier];
    _failed[p.identifier] = [NSDate date];
    if (_central.state == CBManagerStatePoweredOn)
        [_central cancelPeripheralConnection:p];
}

- (void)centralManager:(CBCentralManager *)m didDiscoverPeripheral:(CBPeripheral *)p
     advertisementData:(NSDictionary<NSString *, id> *)data RSSI:(NSNumber *)rssi
{
    NSDate *failed = _failed[p.identifier];
    (void)data;
    (void)rssi;
    if (_mode != RM_NEAR_SEARCH || _trying[p.identifier] || [self linkTo:p] ||
        (failed && -failed.timeIntervalSinceNow < AGAIN_S))
        return;
    _trying[p.identifier] = p;          /* (it is not kept by anybody else) */
    p.delegate = self;
    [m connectPeripheral:p options:nil];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(CONNECT_S * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (self->_trying[p.identifier] == p)
            [self giveUp:p];
    });
}

- (void)centralManager:(CBCentralManager *)m didConnectPeripheral:(CBPeripheral *)p
{
    (void)m;
    [p discoverServices:@[ service_id() ]];
}

- (void)centralManager:(CBCentralManager *)m didFailToConnectPeripheral:(CBPeripheral *)p error:(NSError *)error
{
    (void)m;
    (void)error;
    [self giveUp:p];
}

- (void)centralManager:(CBCentralManager *)m didDisconnectPeripheral:(CBPeripheral *)p error:(NSError *)error
{
    (void)m;
    (void)error;
    [_trying removeObjectForKey:p.identifier];
    _failed[p.identifier] = [NSDate date];
    [self closeWhere:^(RmLink *l) { return [l.host.identifier isEqual:p.identifier]; }];
}

- (void)peripheral:(CBPeripheral *)p didDiscoverServices:(NSError *)error
{
    for (CBService *s in p.services)
        if (!error && [s.UUID isEqual:service_id()]) {
            [p discoverCharacteristics:@[ psm_id() ] forService:s];
            return;
        }
    [self giveUp:p];
}

- (void)peripheral:(CBPeripheral *)p didDiscoverCharacteristicsForService:(CBService *)s error:(NSError *)error
{
    for (CBCharacteristic *c in s.characteristics)
        if (!error && [c.UUID isEqual:psm_id()]) {
            [p readValueForCharacteristic:c];
            return;
        }
    [self giveUp:p];
}

- (void)peripheral:(CBPeripheral *)p didUpdateValueForCharacteristic:(CBCharacteristic *)c error:(NSError *)error
{
    const uint8_t *number = c.value.bytes;
    if (error || c.value.length != 2)
        [self giveUp:p];
    else
        [p openL2CAPChannel:(CBL2CAPPSM)(number[0] | number[1] << 8)];
}

- (void)peripheral:(CBPeripheral *)p didOpenL2CAPChannel:(CBL2CAPChannel *)channel error:(NSError *)error
{
    if (error || !channel || !_trying[p.identifier]) {
        [self giveUp:p];
        return;
    }
    [_trying removeObjectForKey:p.identifier];
    [self open:channel host:p];
}

/* ---- the links ---- */
- (void)open:(CBL2CAPChannel *)channel host:(CBPeripheral *)host
{
    RmLink *l = [RmLink new];
    l.number = near_link_up(NEAR_BLUETOOTH);
    l.channel = channel;
    l.host = host;
    l.rest = [NSMutableData data];
    if (!l.number) {
        [channel.inputStream close];
        [channel.outputStream close];
        if (host)
            [self giveUp:host];
        return;
    }
    [_links addObject:l];
    for (NSStream *s in @[ channel.inputStream, channel.outputStream ]) {
        s.delegate = self;
        [s scheduleInRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        [s open];
    }
}

- (void)closeWhere:(BOOL (^)(RmLink *))which
{
    for (RmLink *l in _links.copy) {
        if (!which(l))
            continue;
        [_links removeObject:l];
        near_link_down(l.number);
        for (NSStream *s in @[ l.channel.inputStream, l.channel.outputStream ]) {
            s.delegate = nil;
            [s close];
            [s removeFromRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        }
        if (l.host)
            [self giveUp:l.host];
    }
}

- (void)drop:(int)number
{
    [self closeWhere:^(RmLink *l) { return (BOOL)(l.number == number); }];
}

- (void)write:(RmLink *)l
{
    NSOutputStream *out = l.channel.outputStream;
    while (out.hasSpaceAvailable) {
        NSInteger n;
        if (!l.rest.length) {
            uint8_t frame[NEAR_FRAME];
            int size = near_link_out(l.number, frame, 0);
            if (size <= 0)
                return;
            [l.rest appendBytes:frame length:(NSUInteger)size];
        }
        n = [out write:l.rest.bytes maxLength:l.rest.length];
        if (n <= 0)
            return;                     /* an error comes as an event as well */
        [l.rest replaceBytesInRange:NSMakeRange(0, (NSUInteger)n) withBytes:NULL length:0];
    }
}

- (void)wake:(int)number
{
    for (RmLink *l in _links)
        if (l.number == number) {
            [self write:l];
            return;
        }
}

- (void)stream:(NSStream *)s handleEvent:(NSStreamEvent)event
{
    RmLink *l = nil;
    uint8_t b[4096];
    for (RmLink *k in _links)
        if (k.channel.inputStream == s || k.channel.outputStream == s)
            l = k;
    if (!l)
        return;
    switch (event) {
    case NSStreamEventHasBytesAvailable:
        while (l.channel.inputStream.hasBytesAvailable) {
            NSInteger n = [l.channel.inputStream read:b maxLength:sizeof b];
            if (n <= 0)
                break;
            if (!near_link_in(l.number, b, (int)n)) {
                [self drop:l.number];
                break;
            }
        }
        break;
    case NSStreamEventHasSpaceAvailable:
        [self write:l];
        break;
    case NSStreamEventEndEncountered:
    case NSStreamEventErrorOccurred:
        [self drop:l.number];
        break;
    default:
        break;
    }
}
@end

/* ---- for near.c ---- */
static RmNear *s_near;                  /* the main thread's */

void near_sys_set(int mode, int alone)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!s_near)
            s_near = [RmNear new];
        [s_near set:mode alone:alone];
    });
    direct_set(mode);
}

void near_sys_wake(int link)
{
    if (direct_wake(link))
        return;
    dispatch_async(dispatch_get_main_queue(), ^{ [s_near wake:link]; });
}

void near_sys_drop(int link)
{
    if (direct_drop(link))
        return;
    dispatch_async(dispatch_get_main_queue(), ^{ [s_near drop:link]; });
}

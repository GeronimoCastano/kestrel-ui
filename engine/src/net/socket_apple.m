/* Live connections on macOS and iOS through NSURLSession, so the system's proxies and
 * certificates apply. */
#import <Foundation/Foundation.h>

#include "net/pin_apple.h"
#include "net/socket.h"
#include "net/failure.h"

@interface KuiWebSocket : NSObject <NSURLSessionWebSocketDelegate>
@end

@implementation KuiWebSocket {
    KuiSocket *_live;
    NSURLSession *_session;
    NSURLSessionWebSocketTask *_task;
    NSOperationQueue *_queue; /* one at a time: every callback and every change runs here */
    BOOL _over, _waiting, _stranger;
}

- (instancetype)initWithLive:(KuiSocket *)live {
    if ((self = [super init])) {
        _live = live;
        _queue = [NSOperationQueue new];
        _queue.maxConcurrentOperationCount = 1;
        /* Someone waits for these messages. At a low priority the system also drops the message
         * that closes a connection, and the server then takes the end for a failure. */
        _queue.qualityOfService = NSQualityOfServiceUserInteractive;
    }
    return self;
}

- (void)start {
    NSURL *url = [NSURL URLWithString:@(_live->url)];
    if (url == nil) { [_queue addOperationWithBlock:^{ [self over:0 reason:nil]; }]; return; }
    NSURLComponents *parts = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
    parts.scheme = [parts.scheme isEqualToString:@"https"] ? @"wss" : @"ws";
    NSMutableURLRequest *call = [NSMutableURLRequest requestWithURL:parts.URL];
    for (NSString *line in [@(_live->headers) componentsSeparatedByString:@"\n"]) {
        NSRange colon = [line rangeOfString:@":"];
        if (colon.location == NSNotFound) continue;
        NSCharacterSet *space = NSCharacterSet.whitespaceAndNewlineCharacterSet;
        [call setValue:[[line substringFromIndex:colon.location + 1] stringByTrimmingCharactersInSet:space]
            forHTTPHeaderField:[[line substringToIndex:colon.location] stringByTrimmingCharactersInSet:space]];
    }
    NSURLSessionConfiguration *config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    config.timeoutIntervalForRequest = 60;
    _session = [NSURLSession sessionWithConfiguration:config delegate:self delegateQueue:_queue];
    _task = [_session webSocketTaskWithRequest:call];
    _task.maximumMessageSize = KUI_SOCKET_MESSAGE_MAX;
    [_task resume];
}

- (void)over:(int)code reason:(NSString *)reason {
    if (_over) return;
    _over = YES;
    const char *text = reason.UTF8String;
    kui_socket_over(_live, code, text != NULL ? text : "", text != NULL ? strlen(text) : 0);
    [_session finishTasksAndInvalidate];
}

- (void)refuse:(NSURLSessionWebSocketCloseCode)code reason:(NSString *)reason {
    [_task cancelWithCloseCode:code reason:[reason dataUsingEncoding:NSUTF8StringEncoding]];
    [self over:(int)code reason:reason];
}

- (void)listen {
    [_task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage *message, NSError *error) {
        [self->_queue addOperationWithBlock:^{
            if (self->_over || error != nil) return; /* didCompleteWithError or didClose says why */
            if (message.type != NSURLSessionWebSocketMessageTypeString) {
                [self refuse:NSURLSessionWebSocketCloseCodeUnsupportedData reason:@"this app reads text messages only"];
                return;
            }
            const char *text = message.string.UTF8String;
            size_t length = [message.string lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
            if (!kui_socket_arrived(self->_live, text, length)) {
                [self refuse:NSURLSessionWebSocketCloseCodeGoingAway reason:@"the app does not read its messages"];
                return;
            }
            [self listen];
        }];
    }];
}

/* A connection that died without a word is found by a ping that gets no answer. */
- (void)ping {
    __weak KuiWebSocket *weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, KUI_SOCKET_PING_MS * NSEC_PER_MSEC),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        KuiWebSocket *strong = weak;
        if (strong == nil) return; /* the connection ended and is gone */
        [strong->_queue addOperationWithBlock:^{
            if (strong->_over) return;
            /* A phone keeps no connection for an app behind another one: each ping would wake its radio. */
            if (strong->_waiting || kui_app_behind()) {
                [strong->_task cancel];
                [strong over:0 reason:nil];
                return;
            }
            strong->_waiting = YES;
            [strong->_task sendPingWithPongReceiveHandler:^(NSError *error) {
                if (error == nil) [strong->_queue addOperationWithBlock:^{ strong->_waiting = NO; }];
            }];
            [strong ping];
        }];
    });
}

- (void)send:(NSString *)text {
    [_queue addOperationWithBlock:^{
        if (self->_over) return;
        [self->_task sendMessage:[[NSURLSessionWebSocketMessage alloc] initWithString:text]
               completionHandler:^(NSError *error) { (void)error; }];
    }];
}

- (void)close {
    /* The queue is serial, so the messages sent before leave first. */
    [_queue addOperationWithBlock:^{
        if (self->_over) return;
        [self->_task cancelWithCloseCode:NSURLSessionWebSocketCloseCodeNormalClosure reason:nil];
        [self over:1000 reason:nil];
    }];
}

- (void)URLSession:(NSURLSession *)session
    didReceiveChallenge:(NSURLAuthenticationChallenge *)challenge
      completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler {
    if (_live->pin.kind == KUI_PIN_NONE) completionHandler(NSURLSessionAuthChallengePerformDefaultHandling, nil);
    else if (!pin_answer(&_live->pin, challenge, completionHandler)) _stranger = YES;
}

/* The pinned server is the one that the app wants, so it is not sent on to another. */
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request
    completionHandler:(void (^)(NSURLRequest *))completionHandler {
    completionHandler(_live->pin.kind == KUI_PIN_NONE ? request : nil);
}

- (void)URLSession:(NSURLSession *)session webSocketTask:(NSURLSessionWebSocketTask *)task
    didOpenWithProtocol:(NSString *)protocol {
    if (_over) return;
    kui_socket_opened(_live);
    [self listen];
    [self ping];
}

- (void)URLSession:(NSURLSession *)session webSocketTask:(NSURLSessionWebSocketTask *)task
    didCloseWithCode:(NSURLSessionWebSocketCloseCode)code reason:(NSData *)reason {
    [self over:(int)code reason:reason != nil ? [[NSString alloc] initWithData:reason encoding:NSUTF8StringEncoding] : nil];
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    if (_stranger) { [self over:KUI_SOCKET_WRONG_CERTIFICATE reason:nil]; return; }
    NSHTTPURLResponse *response = (NSHTTPURLResponse *)task.response;
    BOOL refused = [response isKindOfClass:NSHTTPURLResponse.class] && response.statusCode != 101;
    if (!refused && !_over) _live->failure = failure_of(error);
    [self over:refused ? (int)response.statusCode : (int)_task.closeCode reason:nil];
}

@end

void kui_socket_backend_start(KuiSocket *live) {
    @autoreleasepool {
        KuiWebSocket *socket = [[KuiWebSocket alloc] initWithLive:live];
        live->backend = (void *)CFBridgingRetain(socket);
        [socket start];
    }
}

void kui_socket_backend_send(KuiSocket *live, const char *text, size_t length) {
    @autoreleasepool {
        NSString *message = [[NSString alloc] initWithBytes:text length:length encoding:NSUTF8StringEncoding];
        if (message != nil) [(__bridge KuiWebSocket *)live->backend send:message];
    }
}

void kui_socket_backend_close(KuiSocket *live) {
    @autoreleasepool { [(__bridge KuiWebSocket *)live->backend close]; }
}

void kui_socket_backend_free(KuiSocket *live) {
    CFBridgingRelease(live->backend);
}

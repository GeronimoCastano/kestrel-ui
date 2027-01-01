/* HTTP on macOS and iOS through NSURLSession: the system's proxies, certificates, HTTP/2 and
 * connection reuse apply, and no extra library ships with the app. */
#import <Foundation/Foundation.h>

#include "net/http.h"
#include "net/failure.h"
#include "net/pin_apple.h"

static NSData *response_header_block(NSURLResponse *response) {
    if (![response isKindOfClass:NSHTTPURLResponse.class]) return nil;
    NSDictionary *fields = ((NSHTTPURLResponse *)response).allHeaderFields;
    NSMutableString *block = [NSMutableString string];
    for (id key in fields) [block appendFormat:@"%@: %@\n", key, fields[key]];
    return [block dataUsingEncoding:NSUTF8StringEncoding];
}

/* A redirect from https to http would send the request, and any token in it, where everyone on the
 * network can read it. The app gets the redirect itself as the answer. */
@interface KuiRedirects : NSObject <NSURLSessionTaskDelegate>
@end

@implementation KuiRedirects
- (void)URLSession:(NSURLSession *)session
                          task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response
                    newRequest:(NSURLRequest *)request
             completionHandler:(void (^)(NSURLRequest *))completionHandler {
    (void)session, (void)task;
    bool secure = [response.URL.scheme caseInsensitiveCompare:@"https"] == NSOrderedSame;
    completionHandler(!secure || [request.URL.scheme caseInsensitiveCompare:@"https"] == NSOrderedSame ? request : nil);
}
@end

/* The delegate of a request with a pinned certificate. It has a session of its own, so no other request
 * travels over a connection that the system would not trust. */
@interface KuiPinned : KuiRedirects
@end

@implementation KuiPinned {
    KuiPin _pin;
}
- (instancetype)initWithPin:(KuiPin)pin {
    if ((self = [super init])) _pin = pin;
    return self;
}
- (void)URLSession:(NSURLSession *)session
    didReceiveChallenge:(NSURLAuthenticationChallenge *)challenge
      completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler {
    (void)session;
    pin_answer(&_pin, challenge, completionHandler);
}
@end

static NSURLSessionConfiguration *configured(NSURLSessionConfiguration *config) {
    config.HTTPMaximumConnectionsPerHost = 6;
    config.timeoutIntervalForRequest = 60;
    config.URLCache = nil;  /* apps keep their own caches; responses carry tokens */
    return config;
}

static NSURLSession *shared_session(void) {
    static NSURLSession *session;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        session = [NSURLSession sessionWithConfiguration:configured(NSURLSessionConfiguration.defaultSessionConfiguration) delegate:[KuiRedirects new] delegateQueue:nil];
    });
    return session;
}

void kui_http_backend_start(KuiHttpRequest *request) {
    @autoreleasepool {
        NSURL *url = [NSURL URLWithString:[NSString stringWithUTF8String:request->url]];
        if (url == nil) {
            kui_http_finish(request, 0, NULL, 0, NULL, 0);
            return;
        }
        NSMutableURLRequest *call = [NSMutableURLRequest requestWithURL:url];
        call.HTTPMethod = [NSString stringWithUTF8String:request->method];
        NSString *headers = [NSString stringWithUTF8String:request->headers];
        for (NSString *line in [headers componentsSeparatedByString:@"\n"]) {
            NSRange colon = [line rangeOfString:@":"];
            if (colon.location == NSNotFound) continue;
            NSString *name = [[line substringToIndex:colon.location]
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            NSString *value = [[line substringFromIndex:colon.location + 1]
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            [call setValue:value forHTTPHeaderField:name];
        }
        if (request->body != NULL) {
            call.HTTPBody = [NSData dataWithBytes:request->body length:strlen(request->body)];
        }
        NSString *save = request->save_path != NULL ? [NSString stringWithUTF8String:request->save_path] : nil;
        bool pinned = request->pin.kind != KUI_PIN_NONE;
        int (^status_of)(NSURLResponse *, NSError *) = ^(NSURLResponse *response, NSError *error) {
            if (error != nil) request->failure = pinned && error.code == NSURLErrorCancelled ? KUI_FAILURE_CERTIFICATE : failure_of(error);
            return error == nil && [response isKindOfClass:NSHTTPURLResponse.class]
                ? (int)((NSHTTPURLResponse *)response).statusCode : 0;
        };
        NSURLSession *session = pinned
            ? [NSURLSession sessionWithConfiguration:configured(NSURLSessionConfiguration.ephemeralSessionConfiguration)
                                            delegate:[[KuiPinned alloc] initWithPin:request->pin] delegateQueue:nil]
            : shared_session();
        NSURLSessionTask *task;
        if (save != nil) {
            /* A download goes straight to disk, so a large file never sits in memory. */
            task = [session downloadTaskWithRequest:call
                completionHandler:^(NSURL *location, NSURLResponse *response, NSError *error) {
                    int status = status_of(response, error);
                    if (status >= 200 && status < 300 && rename(location.fileSystemRepresentation, save.fileSystemRepresentation) != 0) {
                        /* Another volume: copy instead. */
                        [NSFileManager.defaultManager removeItemAtPath:save error:nil];
                        if (![NSFileManager.defaultManager copyItemAtPath:location.path toPath:save error:nil]) status = 0;
                    }
                    NSData *headers = response_header_block(response);
                    kui_http_finish(request, status, NULL, 0, headers.bytes, headers.length);
                }];
        } else {
            task = [session dataTaskWithRequest:call
                completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                    NSData *headers = response_header_block(response);
                    kui_http_finish(request, status_of(response, error), data.bytes, data.length,
                                    headers.bytes, headers.length);
                }];
        }
        request->task = (void *)CFBridgingRetain(task);
        [task resume];
        if (pinned) [session finishTasksAndInvalidate];
    }
}

double kui_http_backend_received(KuiHttpRequest *request) {
    return (double)((__bridge NSURLSessionTask *)request->task).countOfBytesReceived;
}

void kui_http_backend_done(KuiHttpRequest *request) {
    CFBridgingRelease(request->task);
}

void kui_http_backend_stop(KuiHttpRequest *request) { [(__bridge NSURLSessionTask *)request->task cancel]; }

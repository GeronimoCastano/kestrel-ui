/* HTTP on macOS and iOS through NSURLSession: the system's proxies, certificates, HTTP/2 and
 * connection reuse apply, and no extra library ships with the app. */
#import <Foundation/Foundation.h>

#include "net/http.h"

static NSData *response_header_block(NSURLResponse *response) {
    if (![response isKindOfClass:NSHTTPURLResponse.class]) return nil;
    NSDictionary *fields = ((NSHTTPURLResponse *)response).allHeaderFields;
    NSMutableString *block = [NSMutableString string];
    for (id key in fields) [block appendFormat:@"%@: %@\n", key, fields[key]];
    return [block dataUsingEncoding:NSUTF8StringEncoding];
}

static NSURLSession *shared_session(void) {
    static NSURLSession *session;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSURLSessionConfiguration *config = [NSURLSessionConfiguration defaultSessionConfiguration];
        config.HTTPMaximumConnectionsPerHost = 6;
        config.timeoutIntervalForRequest = 60;
        config.URLCache = nil;  /* apps keep their own caches; responses carry tokens */
        session = [NSURLSession sessionWithConfiguration:config];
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
        NSURLSessionDataTask *task = [shared_session() dataTaskWithRequest:call
            completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                int status = 0;
                if (error == nil && [response isKindOfClass:NSHTTPURLResponse.class]) {
                    status = (int)((NSHTTPURLResponse *)response).statusCode;
                }
                NSData *headers = response_header_block(response);
                const char *header_bytes = headers != nil ? (const char *)headers.bytes : NULL;
                size_t header_length = headers != nil ? headers.length : 0;
                if (save != nil) {
                    if (status >= 200 && status < 300 && data != nil) {
                        [data writeToFile:save atomically:YES];
                    }
                    kui_http_finish(request, status, NULL, 0, header_bytes, header_length);
                    return;
                }
                kui_http_finish(request, status, data.bytes, data.length, header_bytes, header_length);
            }];
        [task resume];
    }
}

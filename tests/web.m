// SPDX-License-Identifier: MIT
// Render already-instrumented local fixtures only. No live connection or serial APIs.
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
static WKWebView *web;
static NSWindow *window;
static NSString *shot;
static int tries;
static void check(void) {
  [web evaluateJavaScript:@"document.documentElement.dataset.test||''" completionHandler:^(id result,NSError *err){
    if (err) exit(2);
    if (![result length]) {
      if (++tries>140) {fprintf(stderr,"Timed out waiting for WebKit assertions\n");exit(3);}
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_MSEC*100),dispatch_get_main_queue(),^{check();});
      return;
    }
    if (![result isEqual:@"pass"]) {fprintf(stderr,"Assertion: %s\n",[result UTF8String]);exit(4);}
    if ([shot isEqual:@"-"])exit(0);
    [web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage *image,NSError *err2){
      if (!image || err2) exit(5);
      NSBitmapImageRep *bmp=[NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
      NSData *data=[bmp representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
      if (![data writeToFile:shot atomically:YES])exit(6);
      exit(0);
    }];
  }];
}
int main(int argc,const char *argv[]) {
  @autoreleasepool {
    if (argc!=5)return 1;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    CGRect frame=NSMakeRect(0,0,atoi(argv[2]),atoi(argv[3]));
    WKWebViewConfiguration *config=[WKWebViewConfiguration new];
    config.websiteDataStore=[WKWebsiteDataStore nonPersistentDataStore];
    web=[[WKWebView alloc]initWithFrame:frame configuration:config];
    window=[[NSWindow alloc]initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    [window setIgnoresMouseEvents:YES];[window setAlphaValue:0.01];[window setContentView:web];[window orderBack:nil];
    NSURL *url=[NSURL fileURLWithPath:@(argv[1])];shot=@(argv[4]);
    [web loadFileURL:url allowingReadAccessToURL:url];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_MSEC*200),dispatch_get_main_queue(),^{check();});
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC*22),dispatch_get_main_queue(),^{exit(7);});
    [NSApp run];
  }
  return 0;
}

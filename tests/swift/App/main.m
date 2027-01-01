// An app that has the C API from the Swift package above, for scripts/package/test_archive.py.
#import <CHydroidRes/hydroid_res.h>
#import <TargetConditionals.h>
#if TARGET_OS_WATCH
#import <WatchKit/WatchKit.h>
#else
#import <UIKit/UIKit.h>
#endif

int main(int argc, char* argv[]) {
  @autoreleasepool {
    NSLog(@"hydroid-res %s, headers of %s", hydroid_res_version(), HYDROID_RES_VERSION);
#if TARGET_OS_WATCH
    return WKApplicationMain(argc, argv, nil);
#else
    return UIApplicationMain(argc, argv, nil, nil);
#endif
  }
}

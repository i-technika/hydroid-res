// An app that has the C API from the Swift package above, for scripts/package/test_archive.py.
#import <CHydroidRes/hydroid_res.h>
#import <UIKit/UIKit.h>

int main(int argc, char* argv[]) {
  @autoreleasepool {
    NSLog(@"hydroid-res %s, headers of %s", hydroid_res_version(), HYDROID_RES_VERSION);
    return UIApplicationMain(argc, argv, nil, nil);
  }
}

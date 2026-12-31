// SPDX-License-Identifier: MIT
// Decode full firmware frames using a QR library independent of qrcodegen.
// Synthetic host-only vectors, with a leading-zero PIN and a 15-character IP.
#import <Foundation/Foundation.h>
#import <CoreImage/CoreImage.h>
int main(int argc,const char *argv[]) {
    @autoreleasepool {
        if(argc!=4) return 2;
        NSArray *expected=@[@"WIFI:T:WPA;S:FUGUANG-154A;P:fuguang1;;",
                            @"http://192.168.254.253/#p=00010203",
                            @"http://10.0.0.2/#p=98765432"];
        CIContext *ctx=[CIContext contextWithOptions:@{kCIContextUseSoftwareRenderer:@YES}];
        CIDetector *d=[CIDetector detectorOfType:CIDetectorTypeQRCode context:ctx
                                           options:@{CIDetectorAccuracy:CIDetectorAccuracyHigh}];
        for (int i=1;i<4;i++) {
            NSURL *url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[i]]];
            CIImage *im=[CIImage imageWithContentsOfURL:url];
            NSArray *f=[d featuresInImage:im];
            if(f.count!=1 || ![[(CIQRCodeFeature *)f.firstObject messageString]
                               isEqualToString:expected[i-1]]) {
                fprintf(stderr,"Independent QR decode failed for vector %d\n",i);
                return 1;
            }
        }
        puts("PASS Core Image QR decode: AP network + two exact LAN URLs");
    }
    return 0;
}

#include "client/platform/ios/ExportMedia.hpp"

#import <UIKit/UIKit.h>

#include <SDL3/SDL.h>
#include <atomic>

namespace {
    std::atomic<bool> gCancelled{false};

    UIView* GameView() {
        int count = 0;
        SDL_Window** windows = SDL_GetWindows(&count);
        UIView* view = nil;
        for (int i = 0; i < count && !view; ++i) {
            void* handle = SDL_GetPointerProperty(SDL_GetWindowProperties(windows[i]),
                                                  SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
            view = ((__bridge UIWindow*)handle).rootViewController.view;
        }
        SDL_free(windows);
        return view;
    }
}

@interface PerlinExportView : UIView
@property(nonatomic, strong) UILabel* label;
@property(nonatomic, strong) UIProgressView* bar;
@end

@implementation PerlinExportView
- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self)
        return nil;
    self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6];
    self.label = [UILabel new];
    self.label.textColor = UIColor.whiteColor;
    self.label.textAlignment = NSTextAlignmentCenter;
    self.label.font = [UIFont monospacedDigitSystemFontOfSize:15 weight:UIFontWeightRegular];
    self.bar = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    self.bar.progressTintColor = [UIColor colorWithRed:0.5 green:0.78 blue:0.35 alpha:1];
    UIButton* cancel = [UIButton buttonWithType:UIButtonTypeSystem];
    [cancel setTitle:@"Cancel" forState:UIControlStateNormal];
    [cancel setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    [cancel addTarget:self action:@selector(cancel) forControlEvents:UIControlEventTouchUpInside];

    UIStackView* stack = [[UIStackView alloc] initWithArrangedSubviews:@[ self.label, self.bar, cancel ]];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 14;
    stack.layoutMargins = UIEdgeInsetsMake(20, 20, 12, 20);
    stack.layoutMarginsRelativeArrangement = YES;
    stack.backgroundColor = [UIColor colorWithRed:0.12 green:0.125 blue:0.14 alpha:1];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.centerXAnchor constraintEqualToAnchor:self.centerXAnchor],
        [stack.centerYAnchor constraintEqualToAnchor:self.centerYAnchor],
        [stack.widthAnchor constraintEqualToConstant:380],
        [cancel.heightAnchor constraintEqualToConstant:44],
    ]];
    return self;
}
- (void)cancel {
    gCancelled = true;
}
@end

namespace perlin::ios {
    namespace {
        PerlinExportView* gProgress = nil;
    }

    void ShowExportProgress(const std::string& text, float fraction) {
        NSString* shown = [NSString stringWithUTF8String:text.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
          if (shown.length == 0) {
              [gProgress removeFromSuperview];
              gProgress = nil;
              gCancelled = false;
              return;
          }
          if (!gProgress) {
              UIView* game = GameView();
              if (!game)
                  return;
              gProgress = [[PerlinExportView alloc] initWithFrame:game.bounds];
              [game addSubview:gProgress];
          }
          gProgress.label.text = shown;
          gProgress.bar.progress = fraction;
        });
    }

    bool TakeExportCancel() {
        return gCancelled.exchange(false);
    }

    bool PublishMedia(const std::string& path) {
        NSString* file = [NSString stringWithUTF8String:path.c_str()];
        NSString* type = file.pathExtension.lowercaseString;
        if ([@[ @"mp4", @"mov", @"m4v" ] containsObject:type]) {
            if (!UIVideoAtPathIsCompatibleWithSavedPhotosAlbum(file))
                return false;
            dispatch_async(dispatch_get_main_queue(), ^{
              UISaveVideoAtPathToSavedPhotosAlbum(file, nil, nullptr, nullptr);
            });
            return true;
        }
        if (![type isEqualToString:@"png"])
            return false;
        dispatch_async(dispatch_get_main_queue(), ^{
          if (UIImage* image = [UIImage imageWithContentsOfFile:file])
              UIImageWriteToSavedPhotosAlbum(image, nil, nullptr, nullptr);
        });
        return true;
    }

    void ShowPhotos() {
        dispatch_async(dispatch_get_main_queue(), ^{
          NSURL* photos = [NSURL URLWithString:@"photos-redirect://"];
          [UIApplication.sharedApplication openURL:photos options:@{} completionHandler:nil];
        });
    }
}

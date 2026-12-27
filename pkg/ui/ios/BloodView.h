#import <UIKit/UIKit.h>

/// One Blood window that fills its view, for an app whose fields Blood draws and edits. It differs from
/// BloodViewController in what it leaves to the app and in what it never holds:
/// - The layer lies under the bars, the cutout, the home indicator and the keyboard. The app is told how much
///   of it they cover (ui.ios.EV_EDGES), at every frame of the keyboard's movement.
/// - The view itself is what the keyboard writes to. There is no UITextField: a key goes on as it comes. Of a
///   secret field the view knows that it is one, and neither its text nor its length.
/// - Scrolling, its momentum and what stops it are UIScrollView's.
/// Link the app's generated BloodApp.h and archive, BloodView.m and mac/metal_mac.m; not BloodViewController.m,
/// which has the same functions. Main thread only.
@interface BloodView : UIView <UITextInput>
/// `state` is what blood_ios_open gets, at the first layout.
- (instancetype)initWithState:(NSData *)state;
/// The app is in the background, where iOS ends a program that draws: events and `wake` still reach the app, and
/// nothing is presented. The view hears of it from iOS; a scene's delegate that has something to say to the app
/// at that moment says this first.
@property(nonatomic) BOOL away;
/// Something waits for the app outside its window: the next frame looks. In the background, at once.
- (void)wake;
/// ui.ios.EV_EXTERNAL with the app's own number and bytes.
- (void)post:(int32_t)what bytes:(NSData *)bytes;
/// Ends the app's window: blood_ios_close.
- (void)close;
/// The app's window, once blood_ios_open gave it, and a call at that moment, before its first event.
@property(nonatomic, readonly) uint64_t handle;
@property(nonatomic, copy) void (^opened)(uint64_t handle);
/// Called when blood_ios_open or an event of it fails, with the reason. The view does nothing more then.
@property(nonatomic, copy) void (^failed)(NSString *why);
@end

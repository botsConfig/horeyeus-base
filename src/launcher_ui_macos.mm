#import <Cocoa/Cocoa.h>

#include <string>

namespace horeyeus::launcher_ui::detail {

struct NativeWindow {
    NSWindow* window;
    NSTextField* status;
    NSTextField* detail;
    NSProgressIndicator* progress;
};

static NSString* text(const char* value) {
    return [NSString stringWithUTF8String:value ? value : ""];
}

void macos_pump(void*);

void* create_macos_window(const char* version) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSRect frame = NSMakeRect(0, 0, 470, 292);
        NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
            styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
            backing:NSBackingStoreBuffered defer:NO];
        [window setTitle:@"PEROW"];
        [window setReleasedWhenClosed:NO];
        [window center];

        NSView* root = [[NSView alloc] initWithFrame:frame];
        [window setContentView:root];
        NSTextField* title = [NSTextField labelWithString:@"PEROW"];
        [title setFont:[NSFont boldSystemFontOfSize:22]];
        [title setFrame:NSMakeRect(30, 226, 410, 28)];
        [root addSubview:title];
        NSTextField* subtitle = [NSTextField labelWithString:@"Keeping your browser current"];
        [subtitle setTextColor:[NSColor secondaryLabelColor]];
        [subtitle setFrame:NSMakeRect(30, 202, 410, 20)];
        [root addSubview:subtitle];

        NSTextField* status = [NSTextField labelWithString:@"Checking for updates…"];
        [status setFrame:NSMakeRect(30, 148, 410, 25)];
        [root addSubview:status];
        NSTextField* detail = [NSTextField labelWithString:[NSString stringWithFormat:@"Current version  %@", text(version)]];
        [detail setTextColor:[NSColor secondaryLabelColor]];
        [detail setFrame:NSMakeRect(30, 123, 410, 21)];
        [root addSubview:detail];
        NSProgressIndicator* progress = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(30, 91, 410, 12)];
        [progress setIndeterminate:YES];
        [progress setStyle:NSProgressIndicatorStyleBar];
        [progress startAnimation:nil];
        [root addSubview:progress];
        NSTextField* footer = [NSTextField labelWithString:@"Updates are verified before they are installed"];
        [footer setTextColor:[NSColor secondaryLabelColor]];
        [footer setFrame:NSMakeRect(30, 37, 410, 20)];
        [root addSubview:footer];

        NativeWindow* native = new NativeWindow{window, status, detail, progress};
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        return native;
    }
}

void macos_set_status(void* raw, const char* status_text, const char* detail_text) {
    @autoreleasepool {
        auto* native = static_cast<NativeWindow*>(raw);
        if (!native) return;
        [native->status setStringValue:text(status_text)];
        if (detail_text && *detail_text) [native->detail setStringValue:text(detail_text)];
        macos_pump(raw);
    }
}

void macos_pulse(void* raw) {
    (void)raw;
    macos_pump(raw);
}

void macos_pump(void*) {
    @autoreleasepool {
        NSEvent* event;
        while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
            untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES])) {
            [NSApp sendEvent:event];
        }
        [NSApp updateWindows];
    }
}

void macos_close(void* raw) {
    @autoreleasepool {
        auto* native = static_cast<NativeWindow*>(raw);
        if (!native) return;
        [native->progress stopAnimation:nil];
        [native->window orderOut:nil];
        [native->window close];
        [native->window setReleasedWhenClosed:YES];
        delete native;
    }
}

} // namespace horeyeus::launcher_ui::detail

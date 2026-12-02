/*
 * SecureLink: a picture on the macOS pasteboard saved as a PNG file without Qt's image code – saving a pasted
 * screenshot through QImage crashed the app (memmove inside the image writer, 2 Dec 2026). Copyright (C) 2026
 * Securelink s.r.o. GPLv3.
 */
#import <AppKit/AppKit.h>
#include <QString>

// The PNG written to path (true), or false if the pasteboard holds no picture.
bool secureLinkSavePasteboardPicture(const QString &path) {
	@autoreleasepool {
		NSPasteboard *board = [NSPasteboard generalPasteboard];
		NSData *png = [board dataForType:NSPasteboardTypePNG];
		if (!png) {
			NSData *tiff = [board dataForType:NSPasteboardTypeTIFF];
			if (!tiff) return false;
			NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:tiff];
			if (!rep) return false;
			png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
			if (!png) return false;
		}
		return [png writeToFile:path.toNSString() atomically:YES];
	}
}

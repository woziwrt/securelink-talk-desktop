/*
 * SecureLink HTTPS request on macOS through NSURLSession (TLS 1.3; Qt's Secure Transport backend stops at 1.2).
 * The server's certificate must chain to the CA packaged with the app and nothing else. See SecureLinkHttp.hpp.
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkHttp.hpp"

#include "core/path/Paths.hpp"

#import <Foundation/Foundation.h>
#import <Security/Security.h>

#include <QCoreApplication>
#include <QDebug>
#include <QPointer>
#include <QSslCertificate>

@interface SecureLinkTrust : NSObject <NSURLSessionDelegate>
@property(nonatomic, strong) NSArray *anchors;
@end

@implementation SecureLinkTrust
- (void)URLSession:(NSURLSession *)session
    didReceiveChallenge:(NSURLAuthenticationChallenge *)challenge
      completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler {
	if (![challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust]) {
		completionHandler(NSURLSessionAuthChallengePerformDefaultHandling, nil);
		return;
	}
	// the trust already checks the host name; replace the system's roots by ours only
	SecTrustRef trust = challenge.protectionSpace.serverTrust;
	CFErrorRef error = NULL;
	if (self.anchors.count > 0 && SecTrustSetAnchorCertificates(trust, (__bridge CFArrayRef)self.anchors) == errSecSuccess &&
	    SecTrustSetAnchorCertificatesOnly(trust, true) == errSecSuccess && SecTrustEvaluateWithError(trust, &error)) {
		completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:trust]);
		return;
	}
	if (error) {
		qWarning() << "[SecureLinkHttp] server certificate refused:"
		           << QString::fromNSString([(__bridge NSError *)error localizedDescription]);
		CFRelease(error);
	}
	completionHandler(NSURLSessionAuthChallengeCancelAuthenticationChallenge, nil);
}
@end

static NSURLSession *secureLinkSession() {
	static NSURLSession *session = nil;
	if (!session) {
		NSMutableArray *anchors = [[NSMutableArray alloc] init];
		for (const QSslCertificate &cert : QSslCertificate::fromPath(Paths::getAppRootCaFilePath(), QSsl::Pem)) {
			NSData *der = cert.toDer().toNSData();
			SecCertificateRef ref = SecCertificateCreateWithData(NULL, (__bridge CFDataRef)der);
			if (ref) {
				[anchors addObject:(__bridge id)ref];
				CFRelease(ref);
			}
		}
		SecureLinkTrust *trust = [[SecureLinkTrust alloc] init];
		trust.anchors = anchors;
		NSURLSessionConfiguration *config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
		config.timeoutIntervalForRequest = 15;
		config.URLCache = nil;
		session = [NSURLSession sessionWithConfiguration:config delegate:trust delegateQueue:nil];
	}
	return session;
}

void SecureLinkHttp::send(QObject *context, const QUrl &url, const QByteArray &jsonBody, Done done) {
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url.toNSURL()];
	request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
	if (!jsonBody.isEmpty()) {
		request.HTTPMethod = @"POST";
		request.HTTPBody = jsonBody.toNSData();
		[request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
	}
	QPointer<QObject> guard(context);
	const QString host = url.host(); // a copy: the block outlives the caller's url
	NSURLSessionDataTask *task = [secureLinkSession()
	    dataTaskWithRequest:request
	      completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		    int status = 0;
		    if (!error && [response isKindOfClass:[NSHTTPURLResponse class]])
			    status = static_cast<int>(((NSHTTPURLResponse *)response).statusCode);
		    else if (error)
			    qWarning() << "[SecureLinkHttp]" << host << QString::fromNSString(error.localizedDescription);
		    QByteArray body = data ? QByteArray::fromNSData(data) : QByteArray();
		    // back to the thread of the context (the main thread); the guard is read there
		    QMetaObject::invokeMethod(
		        qApp,
		        [guard, done, status, body]() {
			        if (guard) done(status, body);
		        },
		        Qt::QueuedConnection);
	    }];
	[task resume];
}

void SecureLinkHttp::get(QObject *context, const QUrl &url, const QByteArray &authorization, GetDone done) {
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url.toNSURL()];
	request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
	request.timeoutInterval = 30;
	[request setValue:@"text/vcard" forHTTPHeaderField:@"Accept"];
	if (!authorization.isEmpty())
		[request setValue:QString::fromLatin1(authorization).toNSString() forHTTPHeaderField:@"Authorization"];
	QPointer<QObject> guard(context);
	const QString host = url.host();
	NSURLSessionDataTask *task = [secureLinkSession()
	    dataTaskWithRequest:request
	      completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		    int status = 0;
		    QByteArray challenge;
		    if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
			    NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
			    status = static_cast<int>(http.statusCode);
			    NSString *header = [http valueForHTTPHeaderField:@"WWW-Authenticate"];
			    if (header) challenge = QString::fromNSString(header).toLatin1();
		    } else if (error)
			    qWarning() << "[SecureLinkHttp]" << host << QString::fromNSString(error.localizedDescription);
		    QByteArray body = data ? QByteArray::fromNSData(data) : QByteArray();
		    QMetaObject::invokeMethod(
		        qApp,
		        [guard, done, status, body, challenge]() {
			        if (guard) done(status, body, challenge);
		        },
		        Qt::QueuedConnection);
	    }];
	[task resume];
}

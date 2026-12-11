/*
 * SecureLink "block and wipe" on the computer, the last circle (securelink-user wipe; as the emergency wipe on the
 * phones, EmergencyWipe in LinphoneApp.swift). A lost or stolen computer must keep nothing.
 *
 * Until 1.5 the desktop app never asked the server whether it was to be wiped (only the phones did): a computer
 * blocked for wiping kept every conversation, attachment and key on its disk (found 11 Dec 2026).
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */

#ifndef SECURELINK_WIPE_H_
#define SECURELINK_WIPE_H_

#include <memory>

namespace linphone {
class Core;
}

namespace SecureLinkWipe {
// The administrator asked to wipe the last circle on this computer. At once: the file encryption key is forgotten
// (Windows DPAPI file, macOS Keychain item), so nothing the app wrote – messages, LIME and ZRTP keys, attachments,
// the configuration with the lock PIN – can be read again, whatever happens next; the accounts and their logins go.
// Then the app quits, its folders are deleted once nothing holds them open, and it starts again as freshly
// installed. Linphone thread.
void everything(const std::shared_ptr<linphone::Core> &core);

// main(), after App::clean() (the core and its files are closed), while the application object still exists: the
// deletion everything() asked for, then the app starts again. Returns true when a wipe was done.
bool finishAfterExit();

// App::initCore, before anything opens a file: a wipe that could not finish at exit (a file held open, a crash, the
// power went off) is completed now.
void finishPendingAtStart();
} // namespace SecureLinkWipe

#endif

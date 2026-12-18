/*
 * SecureLink: one computer, more circles (as SecureLinkAccounts.swift on the iPhone and SecureLinkAccounts.kt on
 * Android).
 *
 * The first circle signs in through remote provisioning, as before. A sign-in link (invitation or pairing with the
 * phone) of another circle must not use it: liblinphone prunes every stored auth_info before it applies a profile and
 * the profile always writes proxy_0 – the first circle would lose its password and its account. So the app downloads
 * the profile itself and builds the account through the API; the server's own values (directory, support, own name…)
 * travel in the profile's securelink_account section and are kept with the account as custom parameters sl_*.
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#ifndef SECURELINK_ACCOUNTS_H_
#define SECURELINK_ACCOUNTS_H_

#include <QString>
#include <linphone++/linphone.hh>

namespace SecureLinkAccounts {

// the server value [key] of the account (securelink_account of its profile), "" when it has none
std::string setting(const std::shared_ptr<const linphone::Account> &account, const std::string &key);

// The server value [key] for [account]: its own (sl_*); else – an account from remote provisioning – the app-wide
// profile when it belongs to this account's circle or the account is alone ([securelink_account], older servers [app]).
// "" = none. Linphone thread.
std::string value(const std::shared_ptr<linphone::Core> &core,
                  const std::shared_ptr<const linphone::Account> &account,
                  const std::string &key);

// the circle's name for the person: the server's org_name, else the domain. Linphone thread.
std::string circleName(const std::shared_ptr<linphone::Core> &core,
                       const std::shared_ptr<const linphone::Account> &account);

// The login of [account] on its own server. Account::findAuthInfo() matches the user name only: with the same user
// name in two circles it returns the other circle's login (iPhone 11, 1. 12. 2026).
// [exact]: only a login of this user name on this server, never liblinphone's guess – for removing one.
std::shared_ptr<const linphone::AuthInfo> ownAuthInfo(const std::shared_ptr<linphone::Core> &core,
                                                      const std::shared_ptr<linphone::Account> &account,
                                                      bool exact = false);

// Removes [account] with its data. liblinphone then deletes the account's logins by user name and so also the login of
// another circle with the same user name – the other circles would ask for a password at their next registration
// (Zenbook, 7. 12. 2026). Their logins are kept aside and put back. Linphone thread.
void removeAccount(const std::shared_ptr<linphone::Core> &core, const std::shared_ptr<linphone::Account> &account);

// Is [username]@[domain] an account being removed from this computer (removeAccount, the last 2 minutes)? Removing
// first signs off at the server; for an account the server no longer knows, the server asks for the password and the
// app showed "Authentication required" – the user had to cancel and remove again (V16 point 4, Zenbook 17 Dec 2026).
// The removal is local: no password prompt and no wipe question for such an account. Linphone thread.
bool isBeingRemoved(const std::string &username, const std::string &domain);

// An account from remote provisioning keeps its server values in the app-wide sections; once a second circle comes,
// it takes them over as its own (sl_*), so that the next circle's values cannot replace them. Linphone thread.
void adoptAppWideValues(const std::shared_ptr<linphone::Core> &core, const std::shared_ptr<linphone::Account> &account);

// liblinphone leaves no default account when the default one is removed; the first remaining one takes over.
// Linphone thread.
void ensureDefaultAccount(const std::shared_ptr<linphone::Core> &core);

// The directory address of [account]: its own value, else the app-wide profile of its circle, else liblinphone's
// directory list when it is this circle's host, else https://<domain>/dir (every SecureLink server). "" = none.
std::string directoryURL(const std::shared_ptr<linphone::Core> &core,
                         const std::shared_ptr<linphone::Account> &account);

// More circles: liblinphone cannot pick the right password for each directory, so the app downloads them itself
// (app-wide directory list removed when the second circle came). Linphone thread.
bool appDownloadsDirectories(const std::shared_ptr<linphone::Core> &core);

// Downloads every circle's directory with that account's own login into its own contact list; directory lists no
// account owns any more go. Linphone thread (the network itself goes from the main thread).
void refreshDirectories(const std::shared_ptr<linphone::Core> &core);

// The account of the circle [remote] belongs to (each server knows only its own people), else the default one.
std::shared_ptr<linphone::Account> accountFor(const std::shared_ptr<linphone::Core> &core,
                                              const std::shared_ptr<const linphone::Address> &remote);

// a conversation or call log of one of this computer's accounts (Linphone lists only the default account's)
bool isOwnLocalAddress(const std::shared_ptr<linphone::Core> &core,
                       const std::shared_ptr<const linphone::Address> &local);

// the conversations of all accounts, newest first – more circles are one list, the names say the circle
std::list<std::shared_ptr<linphone::ChatRoom>> chatRooms(const std::shared_ptr<linphone::Core> &core,
                                                         const std::string &filter);

// the call logs of all accounts, in the order one account's getCallLogs() gives them
std::list<std::shared_ptr<linphone::CallLog>> callLogs(const std::shared_ptr<linphone::Core> &core);

// The upload server is one for the whole core: before sending an attachment, point it at the server of [room]'s
// circle. Linphone thread.
void useUploadServerOf(const std::shared_ptr<linphone::Core> &core, const std::shared_ptr<linphone::ChatRoom> &room);

// A circle was removed: another account becomes the default one and the removed circle's directory goes (the others
// lose the circle suffix on the next download). Linphone thread.
void afterAccountRemoved(const std::shared_ptr<linphone::Core> &core);

// "Block and wipe" (securelink-user wipe, as the phones – SecureLinkAccounts.wipeIfAsked on the iPhone): the server
// refused [account]'s sign-in. Ask /wipe next to the directory, with the account's own login (a blocked account may
// still ask there), whether its administrator wants this device wiped; at most once a minute per account. Only an
// explicit "wipe" deletes anything – a plain block, a new invitation or a server fault never does: then the account
// and its data go, and with the last circle everything the app keeps on this computer (SecureLinkWipe).
// [why] goes to the log. Linphone thread.
void checkWipe(const std::shared_ptr<linphone::Core> &core,
               const std::shared_ptr<linphone::Account> &account,
               const char *why);
// Downloads the profile behind a sign-in link (https, our servers only – checked by CoreModel::setFetchConfig) and
// adds its account next to the existing ones, or updates the same person of the same server in place. Any thread;
// the result comes as CoreModel::secureLinkAccountAdded(ok, refusal) in the Linphone thread.
void addFromProvisioning(const QString &link);

} // namespace SecureLinkAccounts

#endif

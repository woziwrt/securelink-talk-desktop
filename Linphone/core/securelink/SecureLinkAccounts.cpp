/*
 * SecureLink: one computer, more circles. See SecureLinkAccounts.hpp.
 * Ported from the iPhone (linphone-iphone Linphone/Utils/SecureLinkAccounts.swift, addAccount / adoptPhoneWideValues).
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkAccounts.hpp"

#include "core/App.hpp"
#include "core/login/SecureLinkHttp.hpp"
#include "core/securelink/SecureLinkWipe.hpp"
#include "model/core/CoreModel.hpp"
#include "tool/Utils.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QMap>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include <QUuid>
#include <map>

static const char *Section = "securelink_account";
static const char *ParamPrefix = "sl_";
// the values a circle's server sends about itself (as on the iPhone)
static const char *Keys[] = {
    "domain",          "org_name",       "dir_url",     "upload_url", "admin_uri",           "support_email",
    "privacy_url",     "terms_url",      "request_url", "my_name",    "allow_other_circles", "emergency_name",
    "emergency_phone", "emergency_email"};
// a server from before securelink_account (31. 10. 2026) kept these in [app]
static const char *AppKeys[] = {"admin_uri",   "support_email",  "privacy_url",     "terms_url",
                                "request_url", "emergency_name", "emergency_phone", "emergency_email"};

static std::string domainOf(const std::shared_ptr<const linphone::Account> &account) {
	auto params = account ? account->getParams() : nullptr;
	auto identity = params ? params->getIdentityAddress() : nullptr;
	return identity ? identity->getDomain() : std::string();
}

static std::string userOf(const std::shared_ptr<const linphone::Account> &account) {
	auto params = account ? account->getParams() : nullptr;
	auto identity = params ? params->getIdentityAddress() : nullptr;
	return identity ? identity->getUsername() : std::string();
}

static QString uriOf(const std::shared_ptr<const linphone::Account> &account) {
	auto params = account ? account->getParams() : nullptr;
	auto identity = params ? params->getIdentityAddress() : nullptr;
	return identity ? Utils::coreStringToAppString(identity->asStringUriOnly()) : QString();
}

std::string SecureLinkAccounts::setting(const std::shared_ptr<const linphone::Account> &account,
                                        const std::string &key) {
	auto params = account ? account->getParams() : nullptr;
	return params ? params->getCustomParam(ParamPrefix + key) : std::string();
}

std::string SecureLinkAccounts::value(const std::shared_ptr<linphone::Core> &core,
                                      const std::shared_ptr<const linphone::Account> &account,
                                      const std::string &key) {
	std::string own = setting(account, key);
	if (!own.empty() || !core) return own;
	auto config = core->getConfig();
	const bool alone = core->getAccountList().size() <= 1;
	if (alone || config->getString(Section, "domain", "") == domainOf(account)) {
		std::string wide = config->getString(Section, key, "");
		if (wide.empty() && alone) wide = config->getString("app", key, ""); // a profile from before securelink_account
		return wide;
	}
	return std::string();
}

std::string SecureLinkAccounts::circleName(const std::shared_ptr<linphone::Core> &core,
                                           const std::shared_ptr<const linphone::Account> &account) {
	std::string name = value(core, account, "org_name");
	return name.empty() ? domainOf(account) : name;
}

std::shared_ptr<const linphone::AuthInfo> SecureLinkAccounts::ownAuthInfo(
    const std::shared_ptr<linphone::Core> &core, const std::shared_ptr<linphone::Account> &account, bool exact) {
	const std::string user = userOf(account), domain = domainOf(account);
	if (core && !user.empty()) {
		for (const auto &auth : core->getAuthInfoList())
			if (auth->getUsername() == user && (auth->getDomain() == domain || auth->getRealm() == domain)) return auth;
	}
	return account && !exact ? account->findAuthInfo() : nullptr;
}

// the other circles' logins while one circle is being removed (see removeAccount)
static std::list<std::shared_ptr<linphone::AuthInfo>> keptLogins;

static void restoreKeptLogins() {
	auto core = CoreModel::getInstance()->getCore();
	if (!core) return;
	for (const auto &kept : keptLogins) {
		// only for a circle still on this computer, and only when its login is gone
		bool owner = false;
		for (const auto &account : core->getAccountList())
			owner = owner || (userOf(account) == kept->getUsername() &&
			                  (domainOf(account) == kept->getDomain() || domainOf(account) == kept->getRealm()));
		if (!owner) continue;
		bool present = false;
		for (const auto &auth : core->getAuthInfoList())
			present = present || (auth->getUsername() == kept->getUsername() &&
			                      auth->getDomain() == kept->getDomain() && auth->getRealm() == kept->getRealm());
		if (present) continue;
		lWarning() << "[SecureLink Accounts] the login of" << Utils::coreStringToAppString(kept->getUsername()) << "@"
		           << Utils::coreStringToAppString(kept->getDomain()) << "went with the removed circle – put back";
		core->addAuthInfo(kept);
	}
}

// accounts being removed: "user@domain" → when (seconds), see isBeingRemoved. Linphone thread only.
static std::map<std::string, qint64> beingRemoved;

bool SecureLinkAccounts::isBeingRemoved(const std::string &username, const std::string &domain) {
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	for (auto it = beingRemoved.begin(); it != beingRemoved.end();)
		it = now - it->second > 120 ? beingRemoved.erase(it) : std::next(it);
	return beingRemoved.count(username + "@" + domain) > 0;
}

void SecureLinkAccounts::removeAccount(const std::shared_ptr<linphone::Core> &core,
                                       const std::shared_ptr<linphone::Account> &account) {
	if (!core || !account) return;
	beingRemoved[userOf(account) + "@" + domainOf(account)] = QDateTime::currentSecsSinceEpoch();
	keptLogins.clear();
	for (const auto &other : core->getAccountList()) {
		if (other == account) continue;
		auto auth = ownAuthInfo(core, other, true);
		if (auth) keptLogins.push_back(auth->clone());
	}
	core->removeAccountWithData(account);
	if (keptLogins.empty()) return;
	// liblinphone deletes the logins when the server confirms the unregistration (or at once without a network): look
	// again a while later as well
	for (int ms : {0, 250, 500, 1000, 2000, 5000, 10000, 60000})
		QTimer::singleShot(ms, CoreModel::getInstance().get(), []() { restoreKeptLogins(); });
}

void SecureLinkAccounts::adoptAppWideValues(const std::shared_ptr<linphone::Core> &core,
                                            const std::shared_ptr<linphone::Account> &account) {
	if (!core || !account || !setting(account, "domain").empty()) return;
	auto config = core->getConfig();
	auto params = account->getParams()->clone();
	const std::string domain = domainOf(account);
	if (config->getString(Section, "domain", "") == domain) {
		for (const char *key : Keys)
			params->addCustomParam(std::string(ParamPrefix) + key, config->getString(Section, key, ""));
	} else { // a profile from before securelink_account (31. 10. 2026)
		params->addCustomParam(std::string(ParamPrefix) + "domain", domain);
		params->addCustomParam(std::string(ParamPrefix) + "org_name", domain);
		params->addCustomParam(std::string(ParamPrefix) + "dir_url",
		                       config->getString("misc", "contacts-vcard-list", ""));
		params->addCustomParam(std::string(ParamPrefix) + "upload_url", core->getFileTransferServer());
		for (const char *key : AppKeys)
			params->addCustomParam(std::string(ParamPrefix) + key, config->getString("app", key, ""));
	}
	account->setParams(params);
	// the app-wide directory list would keep failing with two passwords – the app takes it over (refreshDirectories)
	config->cleanEntry("misc", "contacts-vcard-list");
	config->cleanEntry("misc", "fetch_contacts_vcard_list_at_startup");
	lInfo() << "[SecureLink Accounts]" << uriOf(account) << "keeps its server values itself";
}

void SecureLinkAccounts::ensureDefaultAccount(const std::shared_ptr<linphone::Core> &core) {
	if (!core) return;
	auto current = core->getDefaultAccount();
	const auto accounts = core->getAccountList();
	for (const auto &account : accounts)
		if (account == current) return;
	if (accounts.empty()) return;
	lWarning() << "[SecureLink Accounts] no default account," << uriOf(accounts.front()) << "takes over";
	core->setDefaultAccount(accounts.front());
}

// The account of the profile [xml] next to the others. "" = added; otherwise why not (the message the person sees,
// "-" = a plain failure). Linphone thread.
static QString addAccount(const std::shared_ptr<linphone::Core> &core, const std::string &xml) {
	auto factory = linphone::Factory::get();
	auto profile = factory->createConfigFromString("");
	if (!profile || profile->loadFromXmlString(xml) != 0 || !profile->hasSection("proxy_0")) {
		lWarning() << "[SecureLink Accounts] the sign-in link brought no account (expired or already used)";
		return "-";
	}
	auto identity = factory->createAddress(profile->getString("proxy_0", "reg_identity", ""));
	auto server = factory->createAddress(profile->getString("proxy_0", "reg_proxy", ""));
	const std::string username = profile->getString("auth_info_0", "username", "");
	const std::string password = profile->getString("auth_info_0", "passwd", "");
	// another device of the same person (pairing with the phone, securelink-user device) gets the SHA-256 digest of the
	// password, never the password itself (Zenbook, 7. 12. 2026: refused as incomplete)
	const std::string ha1 = profile->getString("auth_info_0", "ha1", "");
	if (!identity || !server || username.empty() || (password.empty() && ha1.empty())) {
		lWarning() << "[SecureLink Accounts] the profile has an incomplete account";
		return "-";
	}
	const std::string domain = identity->getDomain();

	// each circle's administrator decides whether its devices may also hold other circles (allow_other_circles):
	// refused when the new circle or one already here forbids it. A missing value (older servers) allows it.
	std::list<std::shared_ptr<linphone::Account>> others;
	for (const auto &account : core->getAccountList())
		if (domainOf(account) != domain) others.push_back(account);
	if (!others.empty()) {
		for (const auto &account : core->getAccountList())
			SecureLinkAccounts::adoptAppWideValues(core, account);
		const bool newAllows = profile->getString(Section, "allow_other_circles", "1") != "0";
		std::shared_ptr<linphone::Account> forbidding;
		for (const auto &account : others)
			if (SecureLinkAccounts::setting(account, "allow_other_circles") == "0") forbidding = account;
		if (!newAllows || forbidding) {
			std::string who = forbidding ? SecureLinkAccounts::setting(forbidding, "org_name")
			                             : profile->getString(Section, "org_name", domain);
			lWarning() << "[SecureLink Accounts] another circle refused:" << Utils::coreStringToAppString(who)
			           << "does not allow other circles on the device";
			//: "Circle %1 does not allow other circles on this device. Ask its administrator."
			return QCoreApplication::translate("SecureLinkAccounts", "securelink_circles_not_allowed")
			    .arg(Utils::coreStringToAppString(who));
		}
	}

	// the same person again (a new sign-in of the same number) is updated in place: removing and adding it let the old
	// account's unregister delete the binding the new one had just made (Android, 31. 10. 2026)
	std::shared_ptr<linphone::Account> samePerson;
	for (const auto &account : core->getAccountList())
		if (domainOf(account) == domain && userOf(account) == identity->getUsername()) samePerson = account;
	// another number of the same server (a new invitation): the old login of that server goes, other circles stay
	for (const auto &old : core->getAccountList()) {
		if (domainOf(old) != domain || userOf(old) == identity->getUsername()) continue;
		lWarning() << "[SecureLink Accounts] replacing the account" << uriOf(old);
		auto oldAuth = SecureLinkAccounts::ownAuthInfo(core, old);
		SecureLinkAccounts::removeAccount(core, old);
		// its credentials go once it had time to unregister (otherwise the server keeps ringing the old number)
		if (oldAuth) {
			auto auth = oldAuth->clone();
			QTimer::singleShot(10000, CoreModel::getInstance().get(), [auth]() {
				auto core = CoreModel::getInstance()->getCore();
				if (core) core->removeAuthInfo(auth);
			});
		}
	}

	for (const auto &account : core->getAccountList())
		SecureLinkAccounts::adoptAppWideValues(core, account);

	// the same person keeps everything the account has and only takes the profile's values (as Android): brand new
	// parameters made liblinphone drop the conversations' device-list subscriptions
	auto params = samePerson ? samePerson->getParams()->clone() : core->createAccountParams();
	params->setIdentityAddress(identity);
	params->setServerAddress(server);
	auto route = factory->createAddress(profile->getString("proxy_0", "reg_route", ""));
	if (route) params->setRoutesAddresses({route});
	params->setExpires(profile->getInt("proxy_0", "reg_expires", 3600));
	params->enableRegister(true);
	params->enablePublish(false);
	params->enableUnregisterAtStop(false); // as every SecureLink account (CoreModel keepRegistrationAtQuit)
	params->setRealm(profile->getString("proxy_0", "realm", domain));
	auto factoryUri = factory->createAddress(profile->getString("proxy_0", "conference_factory_uri", ""));
	if (factoryUri) params->setConferenceFactoryAddress(factoryUri);
	params->setLimeServerUrl(profile->getString("proxy_0", "lime_server_url", ""));
	params->setLimeAlgo(profile->getString("proxy_0", "lime_algo", ""));
	params->setInstantMessagingEncryptionMandatory(true);
	if (profile->hasSection(Section)) {
		for (const char *key : Keys)
			params->addCustomParam(std::string(ParamPrefix) + key, profile->getString(Section, key, ""));
	} else { // a server from before securelink_account: its values from its own profile, never the app's
		params->addCustomParam(std::string(ParamPrefix) + "domain", domain);
		params->addCustomParam(std::string(ParamPrefix) + "org_name", domain);
		params->addCustomParam(std::string(ParamPrefix) + "dir_url",
		                       profile->getString("misc", "contacts-vcard-list", ""));
		params->addCustomParam(std::string(ParamPrefix) + "upload_url",
		                       profile->getString("misc", "file_transfer_server_url", ""));
		for (const char *key : AppKeys)
			params->addCustomParam(std::string(ParamPrefix) + key, profile->getString("app", key, ""));
	}

	auto auth = factory->createAuthInfo(username, "", password, password.empty() ? ha1 : "",
	                                    profile->getString("auth_info_0", "realm", domain), domain,
	                                    profile->getString("auth_info_0", "algorithm", "SHA-256"));
	if (!auth) {
		lWarning() << "[SecureLink Accounts] the account could not be created";
		return "-";
	}
	core->addAuthInfo(auth); // replaces an old password of the same user name and domain
	if (samePerson) {
		samePerson->setParams(params);
		core->refreshRegisters();
		lInfo() << "[SecureLink Accounts] signed in again as" << uriOf(samePerson);
		SecureLinkAccounts::refreshDirectories(core);
		return QString();
	}
	auto account = core->createAccount(params);
	if (!account || core->addAccount(account) != 0) {
		lWarning() << "[SecureLink Accounts] the account could not be created";
		return "-";
	}
	lInfo() << "[SecureLink Accounts] added the account" << uriOf(account) << "of"
	        << Utils::coreStringToAppString(SecureLinkAccounts::setting(account, "org_name"));
	SecureLinkAccounts::ensureDefaultAccount(core);
	SecureLinkAccounts::refreshDirectories(core);
	return QString();
}

void SecureLinkAccounts::addFromProvisioning(const QString &link) {
	const QUrl url(link);
	// the network goes from the main thread (SecureLinkHttp's Qt access manager lives there), the account is built in
	// the Linphone thread
	App::postCoreAsync([url]() {
		SecureLinkHttp::send(App::getInstance(), url, QByteArray(), [](int code, const QByteArray &body) {
			const std::string xml = code == 200 ? body.toStdString() : std::string();
			if (xml.empty()) lWarning() << "[SecureLink Accounts] downloading the profile failed:" << code;
			App::postModelAsync([xml]() {
				auto model = CoreModel::getInstance();
				auto core = model ? model->getCore() : nullptr;
				const QString refusal = (core && !xml.empty()) ? addAccount(core, xml) : QString("-");
				emit model->secureLinkAccountAdded(refusal.isEmpty(), refusal == "-" ? QString() : refusal);
			});
		});
	});
}

std::string SecureLinkAccounts::directoryURL(const std::shared_ptr<linphone::Core> &core,
                                             const std::shared_ptr<linphone::Account> &account) {
	std::string own = setting(account, "dir_url");
	if (!own.empty()) return own;
	const std::string domain = domainOf(account);
	if (core && !domain.empty()) {
		auto config = core->getConfig();
		if (config->getString(Section, "domain", "") == domain) {
			std::string wide = config->getString(Section, "dir_url", "");
			if (!wide.empty()) return wide;
		}
		// exactly this circle's host: n1's domain securelink.cc is the parent of every other circle's (iPhone
		// 16, 1. 12.)
		std::string vcard = config->getString("misc", "contacts-vcard-list", "");
		if (QUrl(Utils::coreStringToAppString(vcard)).host().toStdString() == domain) return vcard;
	}
	if (domain == "securelink.cc" || QString::fromStdString(domain).endsWith(".securelink.cc"))
		return "https://" + domain + "/dir";
	return std::string();
}

bool SecureLinkAccounts::appDownloadsDirectories(const std::shared_ptr<linphone::Core> &core) {
	if (!core) return false;
	const auto accounts = core->getAccountList();
	return accounts.size() > 1 ||
	       (!accounts.empty() && core->getConfig()->getString("misc", "contacts-vcard-list", "").empty());
}

// RFC 7616 digest (SHA-256, qop=auth) for a GET – the server is /opt/securelink/www/sl-auth.php (as on the iPhone)
static QByteArray digestHeader(const QByteArray &challenge,
                               const QString &user,
                               const QString &storedHa1,
                               const QString &password,
                               const QString &uri) {
	auto sha = [](const QString &text) {
		return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
	};
	QMap<QString, QString> fields;
	static const QRegularExpression pattern("(\\w+)=\"?([^\",]*)\"?");
	auto it = pattern.globalMatch(QString::fromLatin1(challenge));
	while (it.hasNext()) {
		auto m = it.next();
		fields[m.captured(1)] = m.captured(2);
	}
	const QString realm = fields.value("realm"), nonce = fields.value("nonce"), opaque = fields.value("opaque");
	const QString ha1 =
	    !storedHa1.isEmpty() ? storedHa1 : (password.isEmpty() ? QString() : sha(user + ":" + realm + ":" + password));
	if (ha1.isEmpty() || nonce.isEmpty()) return QByteArray();
	const QString cnonce = QUuid::createUuid().toString(QUuid::Id128);
	const QString nc = "00000001";
	const QString response = sha(ha1 + ":" + nonce + ":" + nc + ":" + cnonce + ":auth:" + sha("GET:" + uri));
	return QString("Digest username=\"%1\", realm=\"%2\", nonce=\"%3\", uri=\"%4\", algorithm=SHA-256, qop=auth, "
	               "nc=%5, cnonce=\"%6\", response=\"%7\", opaque=\"%8\"")
	    .arg(user, realm, nonce, uri, nc, cnonce, response, opaque)
	    .toLatin1();
}

// liblinphone downloads a vCard list holding only a raw pointer to it (FriendList::synchronizeFriendsFromServer): a
// list removed while its download ran crashed the app as soon as the server asked for the password (iPhone 11, 7. 12.
// 2026: a wiped circle at start; same SDK here). A removed list is kept alive two minutes, long enough for that
// download. Linphone thread.
static void removeFriendList(const std::shared_ptr<linphone::Core> &core,
                             const std::shared_ptr<linphone::FriendList> &list) {
	static std::list<std::shared_ptr<linphone::FriendList>> removed;
	removed.push_back(list);
	core->removeFriendList(list);
	QTimer::singleShot(120000, CoreModel::getInstance().get(), [list]() { removed.remove(list); });
}

// a new list each time (the list liblinphone made does not let its friends go one by one); with more circles the circle
// goes with each name, so a contact, a call and a message all say it. Linphone thread.
static void fillDirectory(const std::shared_ptr<linphone::Core> &core,
                          const std::string &link,
                          const std::string &name,
                          const std::string &vcards) {
	// unchanged since the last download (same people, same number of circles): keep the list as it is. Replacing it
	// every minute emptied the contacts screen for a moment (Zenbook, 7. 12. 2026)
	static std::map<std::string, std::string> lastLoaded;
	// the circle may have gone while its directory was on the way: a download started just before the removal brought
	// the removed circle's list back (Zenbook, 7. 12. 2026)
	bool owned = false;
	for (const auto &account : core->getAccountList())
		owned = owned || SecureLinkAccounts::directoryURL(core, account) == link;
	if (!owned) {
		lWarning() << "[SecureLink Accounts] directory of" << Utils::coreStringToAppString(name)
		           << "came after its circle was removed – dropped";
		lastLoaded.erase(link);
		return;
	}
	const std::string fingerprint = std::to_string(core->getAccountList().size()) + "|" + name + "|" + vcards;
	bool present = false;
	for (const auto &existing : core->getFriendsLists())
		present = present || existing->getUri() == link;
	if (present && lastLoaded[link] == fingerprint) return;
	lastLoaded[link] = fingerprint;
	for (const auto &old : core->getFriendsLists())
		if (old->getUri() == link) removeFriendList(core, old);
	auto list = core->createFriendList();
	if (!list) return;
	list->setDisplayName(name);
	list->setUri(link);
	list->setType(linphone::FriendList::Type::VCard4);
	core->addFriendList(list);
	const int count = vcards.empty() ? 0 : list->importFriendsFromVcardBuffer(vcards);
	if (core->getAccountList().size() > 1) {
		for (const auto &f : list->getFriends()) {
			f->edit();
			f->setName(f->getName() + " · " + name);
			f->done();
		}
	}
	lInfo() << "[SecureLink Accounts] directory of" << Utils::coreStringToAppString(name) << ":" << count << "people";
}

// directory lists (vCard4 with an address) that no signed-in account owns any more: the circle was removed. Nothing
// goes when the directory of some account is not known – better a stale person for a while than a missing directory.
static void pruneOrphanDirectories(const std::shared_ptr<linphone::Core> &core) {
	std::list<std::string> owned;
	for (const auto &account : core->getAccountList()) {
		std::string link = SecureLinkAccounts::directoryURL(core, account);
		if (link.empty()) return;
		owned.push_back(link);
	}
	if (owned.empty()) return;
	for (const auto &list : core->getFriendsLists()) {
		if (list->getType() != linphone::FriendList::Type::VCard4 || list->getUri().empty()) continue;
		if (std::find(owned.begin(), owned.end(), list->getUri()) != owned.end()) continue;
		lWarning() << "[SecureLink Accounts] directory" << Utils::coreStringToAppString(list->getDisplayName())
		           << "belongs to no signed-in account – removed";
		removeFriendList(core, list);
	}
}

void SecureLinkAccounts::refreshDirectories(const std::shared_ptr<linphone::Core> &core) {
	if (!core) return;
	pruneOrphanDirectories(core);
	for (const auto &account : core->getAccountList()) {
		const std::string link = directoryURL(core, account);
		auto auth = ownAuthInfo(core, account);
		const QString who = uriOf(account);
		const QUrl url(Utils::coreStringToAppString(link));
		if (link.empty() || url.scheme() != "https" || !auth) {
			lWarning() << "[SecureLink Accounts]" << who
			           << ": no directory address or no login – its people cannot be loaded";
			continue;
		}
		const QString user = Utils::coreStringToAppString(auth->getUsername());
		const QString ha1 = QString::fromStdString(auth->getAlgorithm()).toUpper() == "SHA-256"
		                        ? Utils::coreStringToAppString(auth->getHa1())
		                        : QString();
		const QString password = Utils::coreStringToAppString(auth->getPassword());
		const std::string name = circleName(core, account);
		// network from the main thread, the list in the Linphone thread
		App::postCoreAsync([url, user, ha1, password, link, name, who]() {
			auto store = [link, name](const QByteArray &body) {
				const std::string vcards = body.toStdString();
				App::postModelAsync([link, name, vcards]() {
					auto core = CoreModel::getInstance()->getCore();
					if (core) fillDirectory(core, link, name, vcards);
				});
			};
			SecureLinkHttp::get(
			    App::getInstance(), url, QByteArray(),
			    [url, user, ha1, password, who, store](int code, const QByteArray &body, const QByteArray &challenge) {
				    if (code == 200) return store(body);
				    QByteArray header =
				        code == 401 ? digestHeader(challenge, user, ha1, password, url.path()) : QByteArray();
				    if (header.isEmpty()) {
					    lWarning() << "[SecureLink Accounts] directory of" << who << "answered" << code
					               << "– its people stay as they were";
					    return;
				    }
				    SecureLinkHttp::get(App::getInstance(), url, header,
					                    [who, store](int code, const QByteArray &body, const QByteArray &) {
					                        if (code == 200) return store(body);
					                        lWarning() << "[SecureLink Accounts] directory of" << who << "answered"
					                                   << code << "– its people stay as they were";
				                        });
			    });
		});
	}
}

std::shared_ptr<linphone::Account>
SecureLinkAccounts::accountFor(const std::shared_ptr<linphone::Core> &core,
                               const std::shared_ptr<const linphone::Address> &remote) {
	if (!core) return nullptr;
	if (remote)
		for (const auto &account : core->getAccountList())
			if (domainOf(account) == remote->getDomain()) return account;
	return core->getDefaultAccount();
}

bool SecureLinkAccounts::isOwnLocalAddress(const std::shared_ptr<linphone::Core> &core,
                                           const std::shared_ptr<const linphone::Address> &local) {
	if (!core || !local) return false;
	for (const auto &account : core->getAccountList()) {
		auto params = account->getParams();
		auto identity = params ? params->getIdentityAddress() : nullptr;
		if (identity && local->weakEqual(identity)) return true;
	}
	return false;
}

std::list<std::shared_ptr<linphone::ChatRoom>>
SecureLinkAccounts::chatRooms(const std::shared_ptr<linphone::Core> &core, const std::string &filter) {
	std::list<std::shared_ptr<linphone::ChatRoom>> rooms;
	if (!core) return rooms;
	for (const auto &account : core->getAccountList())
		rooms.splice(rooms.end(), account->filterChatRooms(filter));
	rooms.sort([](const std::shared_ptr<linphone::ChatRoom> &a, const std::shared_ptr<linphone::ChatRoom> &b) {
		return a->getLastUpdateTime() > b->getLastUpdateTime();
	});
	return rooms;
}

std::list<std::shared_ptr<linphone::CallLog>>
SecureLinkAccounts::callLogs(const std::shared_ptr<linphone::Core> &core) {
	std::list<std::shared_ptr<linphone::CallLog>> logs;
	if (!core) return logs;
	const auto accounts = core->getAccountList();
	if (accounts.size() == 1) return accounts.front()->getCallLogs();
	bool newestFirst = true; // the direction one account's list has, kept for the merged list
	for (const auto &account : accounts) {
		auto own = account->getCallLogs();
		if (own.size() >= 2) newestFirst = own.front()->getStartDate() >= own.back()->getStartDate();
		logs.splice(logs.end(), own);
	}
	logs.sort([newestFirst](const std::shared_ptr<linphone::CallLog> &a, const std::shared_ptr<linphone::CallLog> &b) {
		return newestFirst ? a->getStartDate() > b->getStartDate() : a->getStartDate() < b->getStartDate();
	});
	return logs;
}

void SecureLinkAccounts::useUploadServerOf(const std::shared_ptr<linphone::Core> &core,
                                           const std::shared_ptr<linphone::ChatRoom> &room) {
	if (!core || !room || core->getAccountList().size() <= 1) return;
	auto account = room->getAccount();
	if (!account) {
		auto local = room->getLocalAddress();
		for (const auto &candidate : core->getAccountList()) {
			auto identity = candidate->getParams() ? candidate->getParams()->getIdentityAddress() : nullptr;
			if (local && identity && local->weakEqual(identity)) account = candidate;
		}
	}
	const std::string url = value(core, account, "upload_url");
	if (!url.empty() && core->getFileTransferServer() != url) {
		lInfo() << "[SecureLink Accounts] attachments now go to" << Utils::coreStringToAppString(url);
		core->setFileTransferServer(url);
	}
}

void SecureLinkAccounts::afterAccountRemoved(const std::shared_ptr<linphone::Core> &core) {
	if (!core || core->getAccountList().empty()) return;
	restoreKeptLogins();
	ensureDefaultAccount(core);
	if (appDownloadsDirectories(core)) refreshDirectories(core);
}

void SecureLinkAccounts::checkWipe(const std::shared_ptr<linphone::Core> &core,
                                   const std::shared_ptr<linphone::Account> &account,
                                   const char *why) {
	if (!core || !account) return;
	const QString who = uriOf(account);
	if (who.isEmpty()) return;
	// a refused sign-in repeats with every registration attempt: ask at most once a minute per account
	static std::map<QString, qint64> lastAsked; // Linphone thread only
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	auto last = lastAsked.find(who);
	if (last != lastAsked.end() && now - last->second < 60) return;
	lastAsked[who] = now;
	const std::string dir = directoryURL(core, account);
	auto auth = ownAuthInfo(core, account, true);
	const QUrl url(Utils::coreStringToAppString(dir.size() > 4 ? dir.substr(0, dir.size() - 4) + "/wipe" : ""));
	if (dir.size() <= 4 || dir.compare(dir.size() - 4, 4, "/dir") != 0 || url.scheme() != "https" || !auth) {
		lWarning() << "[SecureLink Wipe]" << who << ": no directory address or no login – cannot ask about a wipe";
		return;
	}
	const QString user = Utils::coreStringToAppString(auth->getUsername());
	const QString ha1 = QString::fromStdString(auth->getAlgorithm()).toUpper() == "SHA-256"
	                        ? Utils::coreStringToAppString(auth->getHa1())
	                        : QString();
	const QString password = Utils::coreStringToAppString(auth->getPassword());
	lInfo() << "[SecureLink Wipe] asking the server whether" << who << "is to be wiped (" << why << ")";
	// network from the main thread, the deletion in the Linphone thread
	App::postCoreAsync([url, user, ha1, password, who]() {
		auto answer = [who](int code, const QByteArray &body) {
			if (code != 200 || body.trimmed() != "wipe") {
				lInfo() << "[SecureLink Wipe]" << who << ": the server answered" << code << body.trimmed().left(16)
				        << "– nothing is deleted";
				return;
			}
			App::postModelAsync([who]() {
				auto core = CoreModel::getInstance()->getCore();
				if (!core) return;
				std::shared_ptr<linphone::Account> current;
				for (const auto &account : core->getAccountList())
					if (uriOf(account) == who) current = account;
				if (!current) return; // already gone
				lWarning() << "[SecureLink Wipe] the administrator blocked" << who
				           << "to be wiped – deleting the account and its data";
				if (core->getAccountList().size() <= 1) {
					SecureLinkWipe::everything(core); // the last circle: nothing may stay (as the phones)
					return;
				}
				auto login = ownAuthInfo(core, current, true);
				removeAccount(core, current);
				// blocked: no unregistration will come that would take the login along
				if (login) core->removeAuthInfo(login);
				afterAccountRemoved(core);
			});
		};
		SecureLinkHttp::get(
		    App::getInstance(), url, QByteArray(),
		    [url, user, ha1, password, answer](int code, const QByteArray &body, const QByteArray &challenge) {
			    if (code != 401) return answer(code, body);
			    const QByteArray header = digestHeader(challenge, user, ha1, password, url.path());
			    if (header.isEmpty()) return answer(code, QByteArray());
			    SecureLinkHttp::get(
			        App::getInstance(), url, header,
			        [answer](int code, const QByteArray &body, const QByteArray &) { answer(code, body); });
		    });
	});
}

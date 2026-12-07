/*
 * SecureLink: one computer, more circles. See SecureLinkAccounts.hpp.
 * Ported from the iPhone (linphone-iphone Linphone/Utils/SecureLinkAccounts.swift, addAccount / adoptPhoneWideValues).
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkAccounts.hpp"

#include "core/App.hpp"
#include "core/login/SecureLinkHttp.hpp"
#include "model/core/CoreModel.hpp"
#include "tool/Utils.hpp"

#include <QCoreApplication>
#include <QTimer>
#include <QUrl>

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

std::shared_ptr<const linphone::AuthInfo>
SecureLinkAccounts::ownAuthInfo(const std::shared_ptr<linphone::Core> &core,
                                const std::shared_ptr<linphone::Account> &account) {
	const std::string user = userOf(account), domain = domainOf(account);
	if (core && !user.empty()) {
		for (const auto &auth : core->getAuthInfoList())
			if (auth->getUsername() == user && (auth->getDomain() == domain || auth->getRealm() == domain)) return auth;
	}
	return account ? account->findAuthInfo() : nullptr;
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
	if (!identity || !server || username.empty() || password.empty()) {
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
		core->removeAccountWithData(old);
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

	auto auth = factory->createAuthInfo(username, "", password, "", profile->getString("auth_info_0", "realm", domain),
	                                    domain, profile->getString("auth_info_0", "algorithm", "SHA-256"));
	if (!auth) {
		lWarning() << "[SecureLink Accounts] the account could not be created";
		return "-";
	}
	core->addAuthInfo(auth); // replaces an old password of the same user name and domain
	if (samePerson) {
		samePerson->setParams(params);
		core->refreshRegisters();
		lInfo() << "[SecureLink Accounts] signed in again as" << uriOf(samePerson);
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

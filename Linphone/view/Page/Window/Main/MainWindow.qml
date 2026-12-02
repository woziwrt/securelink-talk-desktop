import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import QtQuick.Controls.Basic
import Linphone
import UtilsCpp
import SettingsCpp
import 'qrc:/qt/qml/Linphone/view/Control/Tool/Helper/utils.js' as Utils
import 'qrc:/qt/qml/Linphone/view/Style/buttonStyle.js' as ButtonStyle

AbstractWindow {
	id: mainWindow
    // height: Utils.getSizeWithScreenRatio(982)
    title: applicationName
	// TODO : handle this bool when security mode is implemented
	property bool firstConnection: true
    property int initialWidth
    property int initialHeight
    Component.onCompleted: {
        initialWidth = width
        initialHeight = height
    }

	color: DefaultStyle.grey_0
    minimumWidth: Utils.getSizeWithScreenRatio(1020)
    minimumHeight: Utils.getSizeWithScreenRatio(700)

	signal callCreated()
	property var accountProxy

	// TODO : use this to make the border transparent
	flags: Qt.Window
	// menuBar: Rectangle {
	// 	width: parent.width
    // 	height: Utils.getSizeWithScreenRatio(40)
	// 	color: DefaultStyle.grey_100
	// }

	function openMainPage(connectionSucceed){
		if (!mainStackViewLoader.item || !mainStackViewLoader.item.currentItem || mainStackViewLoader.item.currentItem.objectName !== "mainPage") mainStackViewLoader.item.replace(mainPage, StackView.Immediate)
        //: "Connexion réussie"
        if (connectionSucceed) mainWindow.showInformationPopup(qsTr("information_popup_connexion_succeed_title"),
                                                               //: "Vous êtes connecté en mode %1"
                                                               qsTr("information_popup_connexion_succeed_message").arg(
                                                               //: interopérable
                                                               qsTr("interoperable")))
	}
	function goToCallHistory() {
		openMainPage()
		mainStackViewLoader.item.currentItem.goToCallHistory()
	}
	function goToNewCall() {
		openMainPage()
		mainStackViewLoader.item.currentItem.goToNewCall()
	}
	function displayContactPage(contactAddress) {
		openMainPage()
		mainStackViewLoader.item?.currentItem.displayContactPage(contactAddress)
	}
	function displayCreateContactPage(name, contactAddress) {
		openMainPage()
		mainStackViewLoader.item?.currentItem.createContact(name, contactAddress)
	}
	function displayChatPage(contactAddress) {
		openMainPage()
		mainStackViewLoader.item?.currentItem.displayChatPage(contactAddress)
	}
	function openChat(chat) {
		openMainPage()
		mainStackViewLoader.item?.currentItem.openChat(chat)
	}
	function transferCallSucceed() {
		openMainPage()
        //: "Appel transféré"
        mainWindow.showInformationPopup(qsTr("call_transfer_successful_toast_title"),
                                        //: "Votre correspondant a été transféré au contact sélectionné"
                                        qsTr("call_transfer_successful_toast_message"))
	}
	function initStackViewItem() {
        if(accountProxy && accountProxy.isInitialized) {
            if (accountProxy.haveAccount) openMainPage()
            else if (SettingsCpp.getFirstLaunch()) mainStackViewLoader.item.replace(welcomePage, StackView.Immediate)
            else if (SettingsCpp.assistantGoDirectlyToThirdPartySipAccountLogin) mainStackViewLoader.item.replace(sipLoginPage, StackView.Immediate)
            else mainStackViewLoader.item.replace(loginPage, StackView.Immediate)
        }
    }
	
	function goToLogin() {
		if (SettingsCpp.assistantGoDirectlyToThirdPartySipAccountLogin)
			mainStackViewLoader.item.replace(sipLoginPage)
		else
			mainStackViewLoader.item.replace(loginPage)
	}

	function scheduleMeeting(subject, addresses) {
		openMainPage()
		mainStackViewLoader.item.currentItem.scheduleMeeting(subject, addresses)
	}

	property bool authenticationPopupOpened: false
	Component {
		id: authenticationPopupComp
		AuthenticationDialog{
			onOpened: mainWindow.authenticationPopupOpened = true
			onClosed: {
				mainWindow.authenticationPopupOpened = false
				destroy()
			}
		}
	}

	function reauthenticateAccount(identity, domain, callback){
		if (authenticationPopupOpened) return
		if (mainStackViewLoader.item?.currentItem.objectName === "loginPage" 
		|| mainStackViewLoader.item?.currentItem.objectName === "sipLoginPage")
			return
		console.log("Showing authentication dialog")
		var popup = authenticationPopupComp.createObject(mainWindow, {"identity": identity, "domain": domain, "callback":callback})	// Callback ownership is not passed
		popup.open()
		popup.announce()
	}

	Connections {
		target: SettingsCpp
		function onAssistantGoDirectlyToThirdPartySipAccountLoginChanged() {
            initStackViewItem()
		}
		function onIsSavedChanged(saved) {
            if (saved) UtilsCpp.showInformationPopup(qsTr("information_popup_success_title"),
                                                                   //: "Les changements ont été sauvegardés"
                                                                   qsTr("information_popup_changes_saved"), true, mainWindow)
        }
	}

	Connections {
		target: LoginPageCpp
		function onRegistrationStateChanged() {
			if (LoginPageCpp.registrationState === LinphoneEnums.RegistrationState.Ok) {
				openMainPage(true)
				proposeH264CodecsDownload()
			}
		}
	}

	Loader {
		id: accountProxyLoader
		active: AppCpp.coreStarted
		sourceComponent: AccountProxy {
            onInitializedChanged: if (isInitialized) {
				mainWindow.accountProxy = this
				mainWindow.initStackViewItem()
            }
		}
	}

	Loader {
		id: mainStackViewLoader
		active: AppCpp.coreStarted
		anchors.fill: parent
		sourceComponent: mainStackViewComp
	}

	Loader {
		anchors.fill: parent
		active: !AppCpp.coreStarted
		sourceComponent: splashScreen
	}

	Loader {
		anchors.fill: parent
		active: AppCpp.coreGlobalState === 4
		sourceComponent: ssoPage
	}

	Component {
		id: mainStackViewComp
		StackView {
			id: mainWindowStackView
			// H264 Cisco codec download
			PayloadTypeProxy {
				id: downloadableVideoPayloadTypeProxy
				filterType: PayloadTypeProxy.Video | PayloadTypeProxy.Downloadable
			}
			Repeater {
				id: codecDownloader
				model: null
				Item {
					Component.onCompleted: {
						if (modelData.core.mimeType == "H264")
							Utils.openCodecOnlineInstallerDialog(mainWindow, modelData.core)
					}
				}
			}
			function proposeH264CodecsDownload() {
				codecDownloader.model = downloadableVideoPayloadTypeProxy
			}
		}
	}

	Component {
		id: splashScreen
		Rectangle {
			color: DefaultStyle.grey_0
			Image {
				anchors.centerIn: parent
				source: AppIcons.splashscreenLogo
                sourceSize.width: Utils.getSizeWithScreenRatio(395)
                sourceSize.height: Utils.getSizeWithScreenRatio(395)
                width: Utils.getSizeWithScreenRatio(395)
                height: Utils.getSizeWithScreenRatio(395)
			}
		}
	}
	Component {
		id: welcomePage
		WelcomePage {
			onStartButtonPressed: {
				goToLogin() // Replacing the first item will destroy the old.
				SettingsCpp.setFirstLaunch(false)
			}
		}
	}
	Component {
		id: ssoPage
		Rectangle {
			color: DefaultStyle.grey_0
			Image {
				id: logoImage
				anchors.centerIn: parent
				source: AppIcons.splashscreenLogo
                sourceSize.width: Utils.getSizeWithScreenRatio(395)
                sourceSize.height: Utils.getSizeWithScreenRatio(395)
                width: Utils.getSizeWithScreenRatio(395)
                height: Utils.getSizeWithScreenRatio(395)
			}
			ColumnLayout {
				anchors.top: logoImage.bottom
				anchors.topMargin: Utils.getSizeWithScreenRatio(24)
				anchors.horizontalCenter: parent.horizontalCenter
				Text {
					Layout.alignment: Qt.AlignHCenter
					//: "Trying to connect to single sign on on web page ..."
					text: qsTr("oidc_connection_waiting_message")
					font: Typography.h2
					horizontalAlignment: Text.AlignHCenter
				}
				Text {
					Layout.alignment: Qt.AlignHCenter
					text: UtilsCpp.formatDuration(AppCpp.remainingTimeBeforeOidcTimeout)
					font: Typography.h3m
					horizontalAlignment: Text.AlignHCenter
				}
				Button {
					Layout.alignment: Qt.AlignHCenter
					//: Cancel
					text: qsTr("cancel")
					onClicked: AppCpp.lForceOidcTimeout()
				}
			}
		}
	}
	Component {
		id: loginPage
		LoginPage {
			objectName: "loginPage"
			onGoBack: openMainPage()
			onUseSIPButtonClicked: mainStackViewLoader.item.push(sipLoginPage)
			onGoToRegister: mainStackViewLoader.item.replace(registerPage)
            showBackButton: false
            StackView.onActivated: if (mainWindow.accountProxy?.haveAccount) showBackButton = true
		}
	}
	Component {
		id: sipLoginPage
		SIPLoginPage {
			objectName: "sipLoginPage"
			onGoBack: {
				if(SettingsCpp.assistantGoDirectlyToThirdPartySipAccountLogin){
					openMainPage()
				}else
					mainStackViewLoader.item.pop()
			}
			onGoToRegister: mainStackViewLoader.item.replace(registerPage)
            showBackButton: false
            StackView.onActivated: if (!SettingsCpp.assistantGoDirectlyToThirdPartySipAccountLogin || mainWindow.accountProxy?.haveAccount) showBackButton = true
		}
	}
	Component {
		id: registerPage
		RegisterPage {
			onReturnToLogin: goToLogin()
            //: "Veuillez valider le captcha sur la page web"
            onBrowserValidationRequested: mainWindow.showLoadingPopup(qsTr("captcha_validation_loading_message"), true)
			Connections {
				target: RegisterPageCpp
				function onNewAccountCreationSucceed(withEmail, address, sipIdentityAddress) {
					mainStackViewLoader.item.push(checkingPage, {"registerWithEmail": withEmail, "address": address, "sipIdentityAddress": sipIdentityAddress})
				}
				function onRegisterNewAccountFailed(errorMessage) {
                    //: "Erreur lors de la création"
                    mainWindow.showInformationPopup(qsTr("assistant_register_error_title"), errorMessage, false)
					mainWindow.closeLoadingPopup()
				}
				function onTokenConversionSucceed(){ mainWindow.closeLoadingPopup()}
			}
		}
	}
	Component {
		id: checkingPage
		RegisterCheckingPage {
			id: registerCheckingPage
			onReturnToRegister: mainStackViewLoader.item.pop()
			onSendCode: (code) => {
				RegisterPageCpp.linkNewAccountUsingCode(code, registerWithEmail, sipIdentityAddress)
			}
			Connections {
				target: RegisterPageCpp
				function onLinkingNewAccountWithCodeSucceed() {
					goToLogin()
					//: "Compte créé"
					mainWindow.showInformationPopup(qsTr("assistant_register_success_title"),
													//: "Le compte a été créé. Vous pouvez maintenant vous connecter"
													qsTr("assistant_register_success_message"), true)
				}
				function onLinkingNewAccountWithCodeFailed(errorMessage) {
					registerCheckingPage.errorMessage = ""
					//: "Erreur dans le code de validation"
					if (errorMessage.length === 0) errorMessage = qsTr("assistant_register_error_code")
					registerCheckingPage.errorMessage = errorMessage
				}
			}
		}
	}
	Component {
		id: securityModePage
		SecurityModePage {
			id: securePage
			onModeSelected: (index) => {
				// TODO : connect to cpp part when ready
				var selectedMode = index == 0 ? "chiffrement" : "interoperable"
				console.debug("[SelectMode]User: User selected mode " + selectedMode)
				openMainPage()
			}
		}
	}
	Component {
		id: mainPage
		MainLayout {
			id: mainLayout
			objectName: "mainPage"
			onAddAccountRequest: goToLogin()
			onAccountRemoved: {
				initStackViewItem()
			}
			Connections {
				target: mainWindow
				function onCallCreated(){ mainLayout.callCreated() }
			}
			// StackView.onActivated: connectionSecured(0) // TODO : connect to cpp part when ready
		}
	}


	// SecureLink: the app lock (SecureLinkLock) covers everything in this window until the owner unlocks
	Rectangle {
		id: lockScreen
		anchors.fill: parent
		z: 100000
		visible: SecureLinkLockCpp.locked
		color: DefaultStyle.grey_0
		// Touch ID asks by itself once per locking, a moment after the window is in front and never under the Mac's
		// own lock screen. Asking at every activation looped: a cancelled dialog activated the window again and the
		// next request came before macOS took a finger (Martin 2 Dec 2026). After a cancel: the button below.
		property bool systemAsked: false
		function askSystemSoon() {
			if (visible && !systemAsked && SecureLinkLockCpp.mode === "system") touchIdSoon.restart()
		}
		onVisibleChanged: {
			if (visible) {
				pinInput.text = ""
				SecureLinkLockCpp.clearError()
				systemAsked = false
				if (SecureLinkLockCpp.mode === "system") askSystemSoon()
				else pinInput.forceActiveFocus()
			}
		}
		Component.onCompleted: askSystemSoon()
		Connections {
			target: mainWindow
			function onActiveChanged() {
				if (mainWindow.active) lockScreen.askSystemSoon()
			}
		}
		Connections {
			target: SecureLinkLockCpp
			function onScreenUnlocked() {
				// the Mac was locked meanwhile: one more automatic request after its unlock
				lockScreen.systemAsked = false
				lockScreen.askSystemSoon()
			}
		}
		Timer {
			id: touchIdSoon
			interval: 700
			onTriggered: {
				if (mainWindow.active && lockScreen.visible && !lockScreen.systemAsked
				        && SecureLinkLockCpp.mode === "system" && !SecureLinkLockCpp.screenLocked) {
					lockScreen.systemAsked = true
					SecureLinkLockCpp.unlockWithSystem()
				}
			}
		}
		// nothing under the lock takes a click, a scroll or a key
		MouseArea {
			anchors.fill: parent
			hoverEnabled: true
			acceptedButtons: Qt.AllButtons
			onWheel: (wheel) => wheel.accepted = true
		}
		ColumnLayout {
			anchors.centerIn: parent
			spacing: Utils.getSizeWithScreenRatio(20)
			Image {
				Layout.alignment: Qt.AlignHCenter
				source: AppIcons.splashscreenLogo
				sourceSize.width: Utils.getSizeWithScreenRatio(160)
				sourceSize.height: Utils.getSizeWithScreenRatio(160)
				Layout.preferredWidth: Utils.getSizeWithScreenRatio(160)
				Layout.preferredHeight: Utils.getSizeWithScreenRatio(160)
			}
			Text {
				Layout.alignment: Qt.AlignHCenter
				//: "SecureLink is locked"
				text: qsTr("securelink_lock_title")
				font {
					pixelSize: Typography.h3.pixelSize
					weight: Typography.h3.weight
				}
			}
			TextField {
				id: pinInput
				visible: SecureLinkLockCpp.mode === "pin"
				Layout.alignment: Qt.AlignHCenter
				Layout.preferredWidth: Utils.getSizeWithScreenRatio(240)
				hidden: true
				enabled: SecureLinkLockCpp.blockedSeconds <= 0
				//: "PIN"
				placeholderText: qsTr("securelink_lock_pin_placeholder")
				accessibleName: qsTr("securelink_lock_pin_placeholder")
				validator: RegularExpressionValidator { regularExpression: /[0-9]{0,8}/ }
				Keys.onReturnPressed: unlockPinButton.clicked()
				Keys.onEnterPressed: unlockPinButton.clicked()
			}
			BigButton {
				id: unlockPinButton
				visible: SecureLinkLockCpp.mode === "pin"
				Layout.alignment: Qt.AlignHCenter
				enabled: SecureLinkLockCpp.blockedSeconds <= 0
				style: ButtonStyle.main
				//: "Unlock"
				text: qsTr("securelink_lock_unlock")
				onClicked: {
					if (!SecureLinkLockCpp.unlockWithPin(pinInput.text)) pinInput.text = ""
				}
			}
			BigButton {
				visible: SecureLinkLockCpp.mode === "system"
				Layout.alignment: Qt.AlignHCenter
				style: ButtonStyle.main
				//: "Unlock with %1" (Touch ID / the Mac's password)
				text: qsTr("securelink_lock_unlock_with").arg(SecureLinkLockCpp.systemName)
				onClicked: SecureLinkLockCpp.unlockWithSystem()
			}
			Text {
				Layout.alignment: Qt.AlignHCenter
				visible: text.length > 0
				color: DefaultStyle.danger_500_main
				text: SecureLinkLockCpp.blockedSeconds > 0
					//: "Too many wrong PINs. Try again in %1 s."
					? qsTr("securelink_lock_blocked_countdown").arg(SecureLinkLockCpp.blockedSeconds)
					: SecureLinkLockCpp.error
				font.pixelSize: Typography.p1.pixelSize
			}
		}
	}
}

import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Controls.Basic as Control
import SettingsCpp
import UtilsCpp

AbstractSettingsMenu {
	id: mainItem
	layoutsPath: "qrc:/qt/qml/Linphone/view/Page/Layout/Settings"
    //: "Paramètres"
    titleText: qsTr("settings_title")
	// SecureLink: only what a user should change – the circle's server provisions the network, codecs, encryption and
	// contacts (Petr 1. 12. 2026: as in the phone apps); the app lock first
	families: [
        //: "Security"
        {title: qsTr("settings_securelink_security_title"), layout: "SecuritySettingsLayout"},
        //: "Appels"
        {title: qsTr("settings_calls_title"), layout: "CallSettingsLayout"},
		//: "Transfert d'appel"
        {title: qsTr("settings_call_forward"), layout: "CallForwardSettingsLayout", visible: false},
        //: "Conversations"
        {title: qsTr("settings_conversations_title"), layout: "ChatSettingsLayout", visible: !SettingsCpp.disableChatFeature},
        //: "Contacts"
        {title: qsTr("settings_contacts_title"), layout: "ContactsSettingsLayout", visible: false},
        //: "Réunions"
        {title: qsTr("settings_meetings_title"), layout: "MeetingsSettingsLayout", visible: false},
        //: "Affichage"
        //{title: qsTr("settings_user_interface_title"), layout: "DisplaySettingsLayout"},
        //: "Security"
        //: "Réseau"
        {title: qsTr("settings_network_title"), layout: "NetworkSettingsLayout", visible: false},
        //: "Paramètres avancés"
        {title: qsTr("settings_advanced_title"), layout: "AdvancedSettingsLayout", visible: false}
	]

	onGoBackRequested: mainItem.goBack()
	
	Component.onCompleted: {
		SettingsCpp.isSaved = true
	}
}

import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Controls.Basic as Control
import Linphone
import UtilsCpp
import ConstantsCpp
import SettingsCpp
import 'qrc:/qt/qml/Linphone/view/Style/buttonStyle.js' as ButtonStyle
import "qrc:/qt/qml/Linphone/view/Control/Tool/Helper/utils.js" as Utils


AbstractMainPage {
	Component.onCompleted: SecureLinkInfoCpp.reload() // SecureLink: the circle's contacts

	id: mainItem
	showDefaultItem: false
	
	signal goBack()
	
	leftPanelContent: ColumnLayout {
		id: leftPanel
		Layout.fillWidth: true
		Layout.fillHeight: true
        property real leftMargin: Utils.getSizeWithScreenRatio(45)
        property real rightMargin: Utils.getSizeWithScreenRatio(29)
        spacing: Utils.getSizeWithScreenRatio(5)
		RowLayout {
			Layout.fillWidth: true
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
            spacing: Utils.getSizeWithScreenRatio(8)
			RoundButton {
				icon.source: AppIcons.leftArrow
				style: ButtonStyle.noBackground
				Accessible.name: qsTr("back_previous_menu_accessible_name")
                icon.width: Utils.getSizeWithScreenRatio(24)
                icon.height: Utils.getSizeWithScreenRatio(24)
				onClicked: {
					mainItem.goBack()
				}
			}
			Text {
                Accessible.role: Accessible.Heading
                Accessible.name: text
                //: "Aide"
                text: qsTr("help_title")
				color: DefaultStyle.main2_700
				font: Typography.h2
			}
			Item {
				Layout.fillWidth: true
			}
		}
		Image {
			id: aboutImage
			Layout.fillWidth: true
			Layout.preferredHeight: Utils.getSizeWithScreenRatio(100)
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
			Layout.topMargin: Utils.getSizeWithScreenRatio(41)
			fillMode: Image.PreserveAspectFit
			source: SettingsCpp.themeAboutPictureUrl
			visible: source !== "" && status === Image.Ready
			onStatusChanged: {
				if (status === Image.Error) {
					visible = false
				}
			}
		}
		Text {
			Accessible.role: Accessible.Heading
			Accessible.name: text
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
            Layout.topMargin: Utils.getSizeWithScreenRatio(aboutImage.visible ? 41 : 24)
			Layout.fillWidth: true
            //: "À propos de %1"
            text: qsTr("help_about_title").arg(applicationName)
			color: DefaultStyle.main2_600
			font: Typography.h4
		}
		ColumnLayout {
			Layout.fillWidth: true
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
            Layout.topMargin: Utils.getSizeWithScreenRatio(24)
            spacing: Utils.getSizeWithScreenRatio(32)
			HelpIconLabelButton {
				Layout.fillWidth: true
				iconSource: AppIcons.detective
				isLink: true
                //: "Règles de confidentialité"
                title: qsTr("help_about_privacy_policy_title")
                //: Quelles informations %1 collecte et utilise
                subTitle: qsTr("help_about_privacy_policy_subtitle").arg(applicationName)
				onClicked: {
					rightPanelStackView.clear()
					Qt.openUrlExternally(ConstantsCpp.PrivatePolicyUrl)
				}
			}
			RowLayout {
				HelpIconLabelButton {
					Layout.preferredWidth: width
					Layout.minimumWidth: width
					iconSource: AppIcons.info
					actionable: false
					//: "Version"
					title: qsTr("help_about_version_title")
					subTitle: AppCpp.shortApplicationVersion
				}
				Item{Layout.fillWidth: true}
				MediumButton {
					visible: SettingsCpp.checkForUpdateEnabled
					style: ButtonStyle.tertiary
					Layout.fillWidth: true
					//: Check update
					text: qsTr("help_check_for_update_button_label")
					onClicked: AppCpp.checkForUpdate(true)
				}
			}
			// SecureLink: as the iPhone app's Help – write to support, how it is encrypted, whom to call when a device is lost.
			// One block per circle: a computer may hold more circles, each with its own support and administrator
			Repeater {
				model: SecureLinkInfoCpp.circles
				delegate: ColumnLayout {
					required property var modelData
					// the circle's name in the titles only when there are more circles
					property string circleSuffix: SecureLinkInfoCpp.circles.length > 1 ? " – " + modelData.name : ""
					Layout.fillWidth: true
					spacing: parent ? parent.spacing : 0
					HelpIconLabelButton {
						visible: modelData.support_email.length > 0
						Layout.fillWidth: true
						iconSource: AppIcons.envelope
						isLink: true
						//: "Write to support"
						title: qsTr("securelink_help_write_support") + circleSuffix
						subTitle: modelData.support_email
						onClicked: Qt.openUrlExternally("mailto:" + modelData.support_email + "?subject=SecureLink")
					}
					HelpIconLabelButton {
						visible: modelData.emergency_phone.length > 0 || modelData.emergency_email.length > 0
						Layout.fillWidth: true
						iconSource: AppIcons.phone
						isLink: modelData.emergency_email.length > 0
						//: "Lost a device? Call your administrator"
						title: qsTr("securelink_help_emergency_title") + circleSuffix
						subTitle: [modelData.emergency_name, modelData.emergency_phone, modelData.emergency_email]
							.filter(function(v) { return v.length > 0 }).join(" · ")
						onClicked: {
							if (modelData.emergency_email.length > 0)
								Qt.openUrlExternally("mailto:" + modelData.emergency_email + "?subject=SecureLink")
						}
					}
				}
			}
			HelpIconLabelButton {
				Layout.fillWidth: true
				iconSource: AppIcons.lockSimple
				actionable: false
				//: "Encryption"
				title: qsTr("securelink_help_encryption_title")
				//: "Calls: X448 + ML-KEM-1024 (post-quantum), voice AES-256-GCM, security word. Messages: end-to-end, post-quantum. Connection to the server: TLS 1.3. Encryption cannot be turned off."
				subTitle: qsTr("securelink_help_encryption_text")
			}
			HelpIconLabelButton {
				Layout.fillWidth: true
				iconSource: AppIcons.license
				isLink: true
                //: "Licences GPLv3"
                title: qsTr("help_about_gpl_licence_title")
				// SecureLink: our changes are ours from 2026; the program we build on stays Belledonne's (GPLv3 notice)
				subTitle: '\u00A9 2026 ' + applicationVendor + ' \u00B7 \u00A9 2010-2026 Belledonne Communications'
				onClicked: {
					rightPanelStackView.clear()
					Qt.openUrlExternally(applicationLicenceUrl)
				}
			}
			HelpIconLabelButton {
				visible: false // SecureLink: no public translation project (ConstantsCpp.TranslationUrl is empty)
				Layout.fillWidth: true
				iconSource: AppIcons.world
				isLink: true
				titleLineCount: 2
                //: "Contribuer à la traduction de %1"
                title: qsTr("help_about_contribute_translations_title").arg(applicationName)
				onClicked: {
					rightPanelStackView.clear()
					Qt.openUrlExternally(ConstantsCpp.TranslationUrl)
				}
			}
		}
		Text {
			Accessible.role: Accessible.Heading
			Accessible.name: text
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
            Layout.topMargin: Utils.getSizeWithScreenRatio(32)
			Layout.fillWidth: true
            text: qsTr("help_advanced_title")
			color: DefaultStyle.main2_600
			font: Typography.h4
		}
		HelpIconLabelButton {
			id: troubleShooting
			Layout.fillWidth: true
			Layout.leftMargin: leftPanel.leftMargin
			Layout.rightMargin: leftPanel.rightMargin
            Layout.topMargin: Utils.getSizeWithScreenRatio(24)
			iconSource: AppIcons.debug
			arrowImageVisible: true
            //: "Dépannage"
            title: qsTr("help_troubleshooting_title")
			onClicked: {
				rightPanelStackView.clear()
				rightPanelStackView.push("qrc:/qt/qml/Linphone/view/Page/Layout/Settings/DebugSettingsLayout.qml", { titleText: troubleShooting.title, container: rightPanelStackView })
			}
		}
		Item {
			Layout.fillHeight: true
		}
	}
}

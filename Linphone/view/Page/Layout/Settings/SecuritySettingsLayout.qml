import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Control
import SettingsCpp 1.0
import Linphone
import "qrc:/qt/qml/Linphone/view/Control/Tool/Helper/utils.js" as Utils
import 'qrc:/qt/qml/Linphone/view/Style/buttonStyle.js' as ButtonStyle

// SecureLink: the app lock (SecureLinkLock). The files on disk are always encrypted – no switch for that here.
AbstractSettingsLayout {
	width: parent?.width
	saveButtonVisible: false
	contentModel: [
		{
			//: "App lock"
			title: qsTr("settings_securelink_lock_title"),
			//: "Locks at start, after 5 minutes without mouse or keyboard and when the screen locks. The files on this computer are always encrypted."
			subTitle: qsTr("settings_securelink_lock_subtitle"),
			contentComponent: content
		}
	]
	onSave: {}
	onUndo: {}

	Component {
		id: content
		ColumnLayout {
			spacing: Utils.getSizeWithScreenRatio(16)
			Component.onCompleted: SecureLinkLockCpp.clearError()
			Text {
				Layout.fillWidth: true
				wrapMode: Text.WordWrap
				text: SecureLinkLockCpp.mode === "pin"
					//: "The app is locked with your SecureLink PIN."
					? qsTr("settings_securelink_lock_state_pin")
					: SecureLinkLockCpp.mode === "system"
						//: "The app is locked with %1."
						? qsTr("settings_securelink_lock_state_system").arg(SecureLinkLockCpp.systemName)
						//: "The app lock is off."
						: qsTr("settings_securelink_lock_state_off")
				font {
					pixelSize: Typography.p1.pixelSize
					weight: Typography.p1s.weight
				}
			}
			// a new PIN (also replaces the system lock or an older PIN)
			Text {
				//: "New SecureLink PIN (4–8 digits)"
				text: qsTr("settings_securelink_lock_new_pin")
				font.pixelSize: Typography.p2.pixelSize
			}
			RowLayout {
				spacing: Utils.getSizeWithScreenRatio(10)
				TextField {
					id: pin1
					Layout.preferredWidth: Utils.getSizeWithScreenRatio(160)
					hidden: true
					placeholderText: qsTr("securelink_lock_pin_placeholder")
					accessibleName: qsTr("settings_securelink_lock_new_pin")
					validator: RegularExpressionValidator { regularExpression: /[0-9]{0,8}/ }
				}
				TextField {
					id: pin2
					Layout.preferredWidth: Utils.getSizeWithScreenRatio(160)
					hidden: true
					//: "PIN again"
					placeholderText: qsTr("settings_securelink_lock_pin_again")
					accessibleName: qsTr("settings_securelink_lock_pin_again")
					validator: RegularExpressionValidator { regularExpression: /[0-9]{0,8}/ }
				}
				MediumButton {
					style: ButtonStyle.main
					//: "Lock with this PIN"
					text: qsTr("settings_securelink_lock_set_pin")
					onClicked: {
						if (SecureLinkLockCpp.setupPin(pin1.text, pin2.text)) {
							pin1.text = ""
							pin2.text = ""
						}
					}
				}
			}
			MediumButton {
				visible: SecureLinkLockCpp.systemAvailable && SecureLinkLockCpp.mode !== "system"
				style: ButtonStyle.secondary
				//: "Lock with %1 instead" (Touch ID / the Mac's password)
				text: qsTr("settings_securelink_lock_use_system").arg(SecureLinkLockCpp.systemName)
				onClicked: SecureLinkLockCpp.setupSystem()
			}
			RowLayout {
				visible: SecureLinkLockCpp.enabled
				spacing: Utils.getSizeWithScreenRatio(10)
				MediumButton {
					style: ButtonStyle.secondary
					//: "Lock now"
					text: qsTr("settings_securelink_lock_now")
					onClicked: SecureLinkLockCpp.lockNow()
				}
				MediumButton {
					style: ButtonStyle.noBackground
					//: "Turn the lock off"
					text: qsTr("settings_securelink_lock_off")
					onClicked: SecureLinkLockCpp.disable()
				}
			}
			Text {
				Layout.fillWidth: true
				wrapMode: Text.WordWrap
				visible: text.length > 0
				color: DefaultStyle.danger_500_main
				text: SecureLinkLockCpp.error
				font.pixelSize: Typography.p1.pixelSize
			}
		}
	}
}

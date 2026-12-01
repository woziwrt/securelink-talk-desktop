import QtQuick
import QtQuick.Layouts as Layout
import QtQuick.Effects

import Linphone
import UtilsCpp 1.0
import CustomControls 1.0
import 'qrc:/qt/qml/Linphone/view/Style/buttonStyle.js' as ButtonStyle
import "qrc:/qt/qml/Linphone/view/Control/Tool/Helper/utils.js" as Utils

// =============================================================================
Dialog {
	id: mainItem
    width: Utils.getSizeWithScreenRatio(436)
    rightPadding: Utils.getSizeWithScreenRatio(0)
    leftPadding: Utils.getSizeWithScreenRatio(0)
    topPadding: Utils.getSizeWithScreenRatio(85 + 24)
    bottomPadding: Utils.getSizeWithScreenRatio(24)
	modal: true
	closePolicy: Popup.NoAutoClose

	property var call
	onCallChanged: if(!call) close()
	property bool isTokenVerified: call && call?.core?.tokenVerified || false
	property bool isCaseMismatch: call && call?.core?.isMismatch || false
	property bool securityError: false
	property string localToken: call && call?.core?.localToken || ""
	property bool localTokenIntroduced: false

	function spelled(token) {
		return token.split("").join(" ")
	}

	function isInside(item) {
		return !!item && (Utils.isDescendant(item, mainItem.contentItem) || Utils.isDescendant(item, mainItem.background))
	}

	function focusReason() {
		return FocusNavigator.doesLastFocusWasKeyboard() ? Qt.TabFocusReason : Qt.OtherFocusReason
	}

	function focusLocalToken() {
		if (!mainItem.opened || mainItem.securityError || mainItem.localToken.length === 0)
			return
		var current = localTokenText.Window.activeFocusItem
		if (current === localTokenText) {
			localTokenText.Accessible.announce(localTokenText.Accessible.name)
			return
		}
		if (mainItem.isInside(current) && current.visible && current.activeFocusOnTab)
			return
		localTokenText.forceActiveFocus(mainItem.focusReason())
	}

	function keepFocusInside() {
		if (!mainItem.opened)
			return
		var current = localTokenText.Window.activeFocusItem
		if (mainItem.isInside(current))
			return
		if (mainItem.securityError)
			securityErrorText.forceActiveFocus(mainItem.focusReason())
		else if (mainItem.localToken.length > 0)
			localTokenText.forceActiveFocus(mainItem.focusReason())
	}

	Connections {
		target: localTokenText.Window.window
		function onActiveFocusItemChanged() {
			if (mainItem.opened)
				Qt.callLater(mainItem.keepFocusInside)
		}
	}

	onOpened: {
		localTokenIntroduced = false
		Qt.callLater(focusLocalToken)
	}
	onLocalTokenChanged: Qt.callLater(focusLocalToken)
	onSecurityErrorChanged: if (securityError) Qt.callLater(function() {
		securityErrorText.forceActiveFocus(mainItem.focusReason())
	})
	// property bool firstTry: true

	background: Item {
		anchors.fill: parent
		Rectangle {
			id: backgroundItem
			anchors.fill: parent
			width: mainItem.width
			height: mainItem.implicitHeight
			color: mainItem.securityError
				? DefaultStyle.danger_500_main
				: mainItem.isCaseMismatch
					? DefaultStyle.warning_600
					: DefaultStyle.info_500_main
			radius: mainItem.radius
			Layout.ColumnLayout {
				anchors.top: parent.top
                anchors.topMargin: Utils.getSizeWithScreenRatio(18)
				anchors.horizontalCenter: parent.horizontalCenter
				Item {
                    // spacing: Utils.getSizeWithScreenRatio(14)
					Layout.Layout.preferredWidth: childrenRect.width
					Layout.Layout.preferredHeight: childrenRect.height
					Layout.Layout.fillWidth: true
					Image {
						id: trustShield
						anchors.centerIn: parent
						source: AppIcons.trustedWhite
                        sourceSize.width: Utils.getSizeWithScreenRatio(24)
                        sourceSize.height: Utils.getSizeWithScreenRatio(24)
                        width: Utils.getSizeWithScreenRatio(24)
                        height: Utils.getSizeWithScreenRatio(24)
					}
					EffectImage {
						anchors.left: trustShield.right
                        anchors.leftMargin: Utils.getSizeWithScreenRatio(14)
						visible: mainItem.securityError
						imageSource: AppIcons.shieldWarning
						colorizationColor: DefaultStyle.main2_700
                        width: Utils.getSizeWithScreenRatio(24)
                        height: Utils.getSizeWithScreenRatio(24)
					}
				}
				Text {
                    //: Vérification de sécurité
                    text: qsTr("call_dialog_zrtp_validate_trust_title")
					color: DefaultStyle.grey_0
					Layout.Layout.alignment: Qt.AlignHCenter
					font {
                        pixelSize: Typography.p2l.pixelSize
                        weight: Typography.p2l.weight
					}
				}
				Item{Layout.Layout.fillHeight: true}
			}
			SmallButton {
				visible: !mainItem.securityError
				anchors.top: parent.top
				anchors.right: parent.right
                anchors.topMargin: Utils.getSizeWithScreenRatio(10)
                anchors.rightMargin: Utils.getSizeWithScreenRatio(17)
				style: ButtonStyle.noBackground
                //: "Passer"
                text: qsTr("call_zrtp_sas_validation_skip")
				textColor: DefaultStyle.grey_0
				hoveredTextColor: DefaultStyle.grey_100
				pressedTextColor: DefaultStyle.grey_200
				underline: true
				onClicked: {
					if (call?.core) call.core.lSkipZrtpAuthentication()
					mainItem.close()
				}
			}
		}
		Rectangle {
			z: 1
			width: mainItem.width
            height: Math.round(parent.height - Utils.getSizeWithScreenRatio(85))
			x: parent.x
            y: Math.round(parent.y + Utils.getSizeWithScreenRatio(85))
			color: DefaultStyle.grey_0
			radius: mainItem.radius
		}
		MultiEffect {
			anchors.fill: backgroundItem
			source: backgroundItem
			shadowEnabled: true
			shadowColor: DefaultStyle.grey_900
			shadowBlur: 0.1
			shadowOpacity: 0.1
		}
	}

	content: [
		// SecureLink: one security word for both sides, "matches" / "does not match" – as on the phones, no
		// four-letter guessing game (whose halves did not even agree with the test line's)
		Layout.ColumnLayout {
			visible: !mainItem.securityError
			spacing: Utils.getSizeWithScreenRatio(16)
			Layout.Layout.alignment: Qt.AlignHCenter
			Layout.Layout.fillWidth: true
			Text {
				id: explanationText
				Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(343)
				Layout.Layout.alignment: Qt.AlignHCenter
				horizontalAlignment: Text.AlignHCenter
				text: !mainItem.isTokenVerified && mainItem.isCaseMismatch
					//: "If the other side did not change their device, end the call – somebody may be listening. Otherwise say the security word to each other and confirm it matches."
					? qsTr("call_dialog_zrtp_word_mismatch_message")
					//: "Say the security word to each other. It must be the same on both devices."
					: qsTr("call_dialog_zrtp_word_message")
				wrapMode: Text.WordWrap
				font.pixelSize: Utils.getSizeWithScreenRatio(14)
			}
			Text {
				id: localTokenText
				property bool keyboardFocus: FocusHelper.keyboardFocus
				text: mainItem.call && mainItem.call?.core?.fullToken || "…"
				activeFocusOnTab: true
				Accessible.role: Accessible.StaticText
				Accessible.name: (mainItem.localTokenIntroduced ? "" : qsTr("call_dialog_zrtp_validate_trust_title") + ". " + explanationText.text + " ")
								 + mainItem.spelled(text)
				onActiveFocusChanged: if (!activeFocus && text.length > 0) mainItem.localTokenIntroduced = true
				horizontalAlignment: Text.AlignHCenter
				Layout.Layout.alignment: Qt.AlignHCenter
				color: DefaultStyle.main1_500_main
				font {
					pixelSize: Utils.getSizeWithScreenRatio(44)
					weight: Font.ExtraBold
				}
			}
		},
		Layout.ColumnLayout {
			visible: mainItem.securityError
			spacing: 0

			Text {
				id: securityErrorText
				activeFocusOnTab: mainItem.securityError
				Accessible.role: Accessible.StaticText
				Accessible.name: qsTr("call_dialog_zrtp_validate_trust_letters_do_not_match_text") + " " + qsTr("call_dialog_zrtp_security_alert_message")
                width: Utils.getSizeWithScreenRatio(303)
                // Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(343)
				Layout.Layout.alignment: Qt.AlignHCenter
				Layout.Layout.fillWidth: true
				horizontalAlignment: Text.AlignHCenter
                //: "Le code fourni ne correspond pas."
                text: qsTr("call_dialog_zrtp_validate_trust_letters_do_not_match_text")
				wrapMode: Text.WordWrap
                font.pixelSize: Utils.getSizeWithScreenRatio(14)
			}
			Text {
                width: Utils.getSizeWithScreenRatio(303)
                // Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(343)
				Layout.Layout.alignment: Qt.AlignHCenter
				Layout.Layout.fillWidth: true
				horizontalAlignment: Text.AlignHCenter
                //: "La confidentialité de votre appel peut être compromise !"
                text: qsTr("call_dialog_zrtp_security_alert_message")
				wrapMode: Text.WordWrap
                font.pixelSize: Utils.getSizeWithScreenRatio(14)
			}
		}
	]

	buttons: Layout.ColumnLayout {
		Layout.Layout.alignment: Qt.AlignHCenter
		spacing: Utils.getSizeWithScreenRatio(10)
		// a changed key looks exactly like a man-in-the-middle through a compromised server: ending the call first
		MediumButton {
			Layout.Layout.alignment: Qt.AlignHCenter
			Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(247)
			visible: mainItem.securityError || (!mainItem.isTokenVerified && mainItem.isCaseMismatch)
			style: ButtonStyle.phoneRed
			onClicked: if(mainItem.call) mainItem.call.core.lTerminate()
			spacing: Utils.getSizeWithScreenRatio(15)
			//: "Raccrocher"
			text: qsTr("call_action_hang_up")
		}
		MediumButton {
			Layout.Layout.alignment: Qt.AlignHCenter
			Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(247)
			visible: !mainItem.securityError
			style: ButtonStyle.phoneGreen
			//: "It matches"
			text: qsTr("call_dialog_zrtp_word_matches")
			onClicked: {
				// the SDK confirms through the other side's half: the whole word minus our own half
				var full = (mainItem.call?.core?.fullToken || "").replace(" ", "")
				var mine = mainItem.localToken
				var theirs = full.length === 4 ? (full.indexOf(mine) === 0 ? full.substring(2) : full.substring(0, 2)) : ""
				if (mainItem.call) mainItem.call.core.lCheckAuthenticationTokenSelected(theirs)
			}
		}
		MediumButton {
			Layout.Layout.alignment: Qt.AlignHCenter
			Layout.Layout.preferredWidth: Utils.getSizeWithScreenRatio(247)
			visible: !mainItem.securityError && !(!mainItem.isTokenVerified && mainItem.isCaseMismatch)
			color: DefaultStyle.grey_0
			borderColor: DefaultStyle.danger_500_main
			textColor: DefaultStyle.danger_500_main
			//: "It does not match"
			text: qsTr("call_dialog_zrtp_word_does_not_match")
			onClicked: if(mainItem.call) mainItem.call.core.lCheckAuthenticationTokenSelected(" ")
		}
	}
}

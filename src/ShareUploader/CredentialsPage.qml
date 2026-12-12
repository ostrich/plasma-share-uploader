pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FormPage {
    id: root

    required property CredentialController controller
    required property TargetDraft draft
    readonly property bool writable: draft.editable && draft.hasObject && !draft.formErrors && !controller.busy
    readonly property var bindings: controller.bindings
    // A negative selection requires an explicit choice. The last entry adds a field.
    property int selection: -1
    readonly property var binding: bindings[selection] ?? null
    readonly property bool adding: selection === bindings.length
    readonly property bool chosen: binding !== null || adding
    readonly property bool changingKey: binding !== null && key.text !== binding.key
    readonly property bool walletOnly: binding !== null && !changingKey
    readonly property bool basic: mode.currentIndex === 2
    readonly property list<string> places: [qsTr("Header"), qsTr("Query parameter"), qsTr("Multipart field"),
        qsTr("URL encoded form field"), qsTr("JSON body"), qsTr("Endpoint URL")]

    function selectBinding(index: int) {
        store.close();
        forget.close();
        secret.clear();
        username.clear();
        selection = index;
        const entry = controller.bindings[index];
        mode.currentIndex = entry?.mode ?? 0;
        location.currentIndex = entry?.location ?? 0;
        field.text = entry?.field ?? "Authorization";
        key.manual = false;
        key.text = entry?.key ?? (index < 0 ? "" : controller.suggestedKey);
    }

    function resetInputs() {
        selectBinding(controller.bindings.length > 1 ? -1 : 0);
    }

    function apply(saveSecret: bool) {
        if (!writable || !chosen)
            return;
        const value = saveSecret ? secret.text : "";
        if (adding)
            controller.addBinding(mode.currentIndex, location.currentIndex, field.text, key.text, value, username.text, saveSecret);
        else
            controller.useBinding(selection, key.text, value, username.text, saveSecret);
    }

    Component.onCompleted: resetInputs()

    Connections {
        target: root.controller

        function onChanged() {
            if (root.adding && !key.manual)
                key.text = root.controller.suggestedKey;
        }
        function onClearSecret() {
            secret.clear();
            username.clear();
        }
        function onBindingsChanged() {
            root.resetInputs();
        }
        function onResetRequested() {
            root.resetInputs();
        }
    }

    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        text: !root.draft.hasObject ? qsTr("Repair the target in JSON before configuring credentials.")
            : root.draft.formErrors ? qsTr("Finish incomplete entries before editing credentials. Use Details to find them.")
            : !root.draft.editable ? qsTr("This target is read-only. Customize it or set up a copy to edit credentials.")
            : !root.chosen ? qsTr("Choose a request field to edit. Each field may use a different wallet credential.")
            : root.adding ? qsTr("Add a KWallet reference to a request field. Anonymous targets need no credentials.")
            : root.binding.mode === 3 ? qsTr("The request uses a custom expression. Changing the wallet name preserves the surrounding text.")
            : qsTr("Store a secret under the current name to keep the request unchanged. Choose a new name to use a separate credential.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    Label {
        visible: root.bindings.length > 0
        text: qsTr("Request field")
    }
    ComboBox {
        id: selector

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.bindings.length > 0
        objectName: "credentialBinding"
        enabled: !root.controller.busy
        model: root.bindings.map(entry => entry.label).concat(root.draft.editable ? [qsTr("Add a new binding…")] : [])
        currentIndex: root.selection
        displayText: currentIndex < 0 ? qsTr("Choose a binding…") : currentText
        ToolTip.text: displayText
        ToolTip.visible: hovered

        onActivated: index => root.selectBinding(index)
    }

    Label {
        visible: root.chosen
        text: qsTr("Authentication")
    }
    ComboBox {
        id: mode

        Layout.fillWidth: true
        objectName: "credentialMode"
        visible: root.chosen
        enabled: root.writable && (root.adding || (root.binding?.canSwitch === true && !root.changingKey && !secret.text.length))
        model: root.adding ? [qsTr("API key"), qsTr("Bearer token"), qsTr("Basic authentication")]
            : root.binding?.canSwitch ? [qsTr("API key"), qsTr("Bearer token")]
            : [qsTr("API key"), qsTr("Bearer token"), qsTr("Basic authentication"), qsTr("Custom expression")]

        onActivated: index => {
            if (root.binding) {
                const selected = root.selection;
                root.controller.setBearer(selected, index === 1);
                root.selectBinding(selected);
            } else {
                if (index !== 2)
                    username.clear();
                if (index === 0)
                    return;
                location.currentIndex = 0;
                field.text = "Authorization";
            }
        }
    }
    Label {
        visible: root.adding
        text: qsTr("Place in")
    }
    ComboBox {
        id: location

        Layout.fillWidth: true
        objectName: "credentialLocation"
        visible: root.adding
        enabled: root.writable && mode.currentIndex === 0
        model: root.places.slice(0, 5)
    }
    Label {
        visible: root.adding
        text: qsTr("Field name")
    }
    TextField {
        id: field

        Layout.fillWidth: true
        objectName: "credentialField"
        visible: root.adding
        enabled: root.writable && mode.currentIndex === 0
    }
    Label {
        visible: root.chosen
        text: qsTr("Wallet name")
    }
    TextField {
        id: key

        property bool manual: false

        Layout.fillWidth: true
        objectName: "credentialKey"
        visible: root.chosen
        readOnly: !root.writable

        onTextEdited: manual = true
    }
    Label {
        visible: root.chosen && root.basic && root.draft.editable
        text: qsTr("Username")
    }
    TextField {
        id: username

        Layout.fillWidth: true
        objectName: "credentialUsername"
        enabled: root.writable
        visible: root.chosen && root.basic && root.draft.editable
    }
    Label {
        visible: root.chosen && root.draft.editable
        text: root.basic ? qsTr("Password") : qsTr("Secret")
    }
    TextField {
        id: secret

        Layout.fillWidth: true
        echoMode: TextInput.Password
        enabled: root.writable
        visible: root.chosen && root.draft.editable
        objectName: "credentialSecret"
        placeholderText: root.basic ? qsTr("Password for the username above") : qsTr("Enter the value without an authentication prefix")
    }
    RowLayout {
        Layout.columnSpan: 2
        visible: root.chosen && root.draft.editable
        enabled: root.writable && key.text.length > 0

        Button {
            objectName: "storeSecret"
            text: root.walletOnly ? qsTr("Store secret…") : qsTr("Store and link…")
            enabled: secret.text.length > 0
            onClicked: store.open()
        }
        Button {
            objectName: "linkCredential"
            visible: !root.walletOnly
            enabled: !secret.text.length && !username.text.length
            text: qsTr("Use existing credential")
            onClicked: root.apply(false)
        }
    }

    Label {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.controller.message
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    RowLayout {
        Layout.columnSpan: 2
        Button {
            enabled: !root.controller.busy && root.draft.hasObject && !root.draft.formErrors
            text: qsTr("Check credentials")
            onClicked: root.controller.check()
        }
        Button {
            objectName: "unlinkCredential"
            visible: root.binding?.canUnlink === true && root.draft.editable
            enabled: root.writable && root.walletOnly
            text: qsTr("Remove request field")
            onClicked: root.controller.unlink(root.selection)
        }
    }
    Button {
        Layout.columnSpan: 2
        visible: root.chosen && root.draft.editable
        enabled: root.writable && key.text.length > 0
        text: qsTr("Forget stored credential…")
        onClicked: forget.open()
    }

    component ConfirmationText: ScrollView {
        id: scroll

        property alias text: message.text

        leftPadding: 16
        rightPadding: 16
        topPadding: 8
        bottomPadding: 8
        implicitHeight: Math.min(message.implicitHeight, 260) + topPadding + bottomPadding
        contentWidth: availableWidth
        clip: true

        Label {
            id: message
            width: scroll.availableWidth
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    Dialog {
        id: store

        anchors.centerIn: Overlay.overlay
        modal: true
        objectName: "confirmStore"
        standardButtons: Dialog.Save | Dialog.Cancel
        title: qsTr("Store secret in KWallet?")
        width: Math.min(520, Overlay.overlay.width - 40)

        onAccepted: root.apply(true)

        contentItem: ConfirmationText {
            text: qsTr("Saving “%1” immediately replaces its secret for every target using that name. Discarding the draft cannot undo this.").arg(key.text)
                + "\n\n" + (root.walletOnly ? qsTr("The request will stay unchanged.")
                    : qsTr("The draft will link %1 to this name. Save the target to apply the link.").arg(root.binding?.label ?? (location.currentText + " " + field.text)))
        }
    }
    Dialog {
        id: forget

        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.No
        title: qsTr("Forget credential")
        width: Math.min(500, Overlay.overlay.width - 40)

        onAccepted: root.controller.remove(key.text)

        contentItem: ConfirmationText {
            text: qsTr("Remove “%1” from KWallet? Other targets referencing this name will need a replacement.").arg(key.text)
        }
    }
}

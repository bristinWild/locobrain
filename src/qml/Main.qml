// LocoBrain: app shell (approved design, docs/DEVELOPMENT.md §6).
//
// Sidebar on the left; Welcome, Project, Chat, Setup or Settings on the right. All data
// flows through Store.qml; the backend is LocoBrain's C++ replica
// (src/locobrain.rep), reached with logos.module("locobrain").

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    Theme {
        id: appTheme
        // Light by default; dark, or follow the system, from Settings.
        dark: appStore.themeMode === "dark"
              || (appStore.themeMode === "system" && Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
    }

    Store {
        id: appStore
        backend: logos.module("locobrain")
        onNotice: function (text, isError) { toast.show(text, isError) }
    }

    Connections {
        target: logos
        ignoreUnknownSignals: true
        function onViewModuleReadyChanged(moduleName, isReady) {
            if (moduleName === "locobrain") appStore.viewReady = isReady && appStore.backend !== null
        }
    }

    Component.onCompleted: {
        appStore.viewReady = appStore.backend !== null && logos.isViewModuleReady("locobrain")
        appStore.checkGateway(true)
    }

    Rectangle { anchors.fill: parent; color: appTheme.surface }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            Layout.fillHeight: true
            Layout.preferredWidth: 260
            store: appStore; theme: appTheme
            onNewProjectRequested: newProjectDialog.openWith("")
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            WelcomePage {
                id: welcomePage
                anchors.fill: parent
                visible: appStore.page === "home" || (appStore.page === "project" && !appStore.currentProject)
                store: appStore; theme: appTheme
                onNewProjectRequested: newProjectDialog.openWith("")
            }
            ProjectPage {
                id: projectPage
                anchors.fill: parent
                visible: appStore.page === "project" && !!appStore.currentProject
                store: appStore; theme: appTheme
                project: appStore.currentProject
                onRenameRequested: renameDialog.openWith(appStore.currentProject ? appStore.currentProject.name : "")
                onDeleteRequested: deleteDialog.open()
                onAddNoteRequested: noteDialog.openNew()
                onEditNoteRequested: function (source) { noteDialog.openEdit(source) }
                onImportRequested: importDialog.openAt("")
                onDeleteSourceRequested: function (source) { deleteSourceDialog.source = source; deleteSourceDialog.open() }
                onPassageRequested: function (passage) { passageDialog.show(passage) }
                onMapRequested: function (sourceId) { appStore.openMap(sourceId) }
                onFactAddRequested: factDialog.openFor("", "")
                onFactEditRequested: function (fact) { factDialog.openFor(fact.id, fact.text) }
                onCopyRequested: function (text, message) { root.copyText(text, message) }
            }
            ChatPage {
                id: chatPage
                anchors.fill: parent
                visible: appStore.page === "chat" && !!appStore.conversation
                store: appStore; theme: appTheme
                onRenameRequested: renameChatDialog.openWith(appStore.conversation ? appStore.conversation.title : "")
                onDeleteRequested: deleteChatDialog.open()
                onCopyRequested: function (text) { root.copyText(text) }
                // LocoBrain never opens a link from an answer by itself.
                onLinkRequested: function (url) { root.copyText(url, "Link copied. Paste it in your browser to open it.") }
                onPassageRequested: function (passage) { passageDialog.show(passage) }
                onRememberRequested: function (text) { factDialog.openFor("", text) }
            }
            MapPage {
                id: mapPage
                anchors.fill: parent
                visible: appStore.page === "map"
                store: appStore; theme: appTheme
                onPassageRequested: function (passage) { passageDialog.show(passage) }
            }
            SetupPage {
                id: setupPage
                anchors.fill: parent
                visible: appStore.page === "setup"
                store: appStore; theme: appTheme
                onCopyRequested: function (text) { root.copyText(text) }
            }
            SettingsPage {
                id: settingsPage
                anchors.fill: parent
                visible: appStore.page === "settings"
                store: appStore; theme: appTheme
                onCopyRequested: function (text) { root.copyText(text) }
            }

            PageFade { target: welcomePage }
            PageFade { target: projectPage }
            PageFade { target: chatPage }
            PageFade { target: mapPage }
            PageFade { target: setupPage }
            PageFade { target: settingsPage }

            Toast {
                id: toast
                theme: appTheme
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 16
                z: 10
            }
        }
    }

    // Locked (2.4): the passphrase screen covers everything.
    LockScreen {
        anchors.fill: parent
        visible: appStore.locked
        store: appStore; theme: appTheme
        z: 20
    }

    // Startup / failure overlay: until the backend reports ready.
    Rectangle {
        anchors.fill: parent
        visible: !appStore.ready && !appStore.locked
        color: appTheme.sidebar
        ColumnLayout {
            anchors.centerIn: parent
            spacing: 8
            Text { Layout.alignment: Qt.AlignHCenter; text: "LocoBrain"; color: appTheme.text; font.family: appTheme.font; font.pixelSize: 20; font.weight: Font.DemiBold }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: appStore.status && appStore.status !== "Ready" ? appStore.status : "Starting…"
                textFormat: Text.PlainText
                color: appTheme.textSecondary; font.family: appTheme.font; font.pixelSize: 13
            }
            // Basecamp before 0.4.1 never tells the backend it may start, so it
            // stays here: after a while, say what LocoBrain needs.
            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 380
                Layout.topMargin: 6
                visible: startupSlow.slow && !(appStore.status && appStore.status !== "Ready" && appStore.status !== "Starting…")
                text: "This is taking longer than it should. LocoBrain needs Logos Basecamp 0.4.1 or newer: if yours is older, update Basecamp and open LocoBrain again."
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                color: appTheme.textSecondary; font.family: appTheme.font; font.pixelSize: 12
            }
        }
        Timer {
            id: startupSlow
            property bool slow: false
            interval: 12000
            running: !appStore.ready && !appStore.locked && !slow
            onTriggered: slow = true
        }
    }

    TextPromptDialog {
        id: newProjectDialog
        theme: appTheme
        title: "New project"
        label: "Project name"
        placeholder: "e.g. Forumer"
        confirmText: "Create project"
        onSubmitted: function (text) {
            appStore.createProject(text, function (ok, err) { if (ok) newProjectDialog.close(); else newProjectDialog.error = err })
        }
    }

    TextPromptDialog {
        id: renameDialog
        theme: appTheme
        title: "Rename project"
        label: "Project name"
        confirmText: "Rename"
        onSubmitted: function (text) {
            if (!appStore.currentProject) { renameDialog.close(); return }
            appStore.renameProject(appStore.currentProject.id, text, function (ok, err) { if (ok) renameDialog.close(); else renameDialog.error = err })
        }
    }

    // Keyboard: ⌘N / Ctrl+N new chat, ⌘⇧N / Ctrl+Shift+N new project, Esc
    // stops an answer. (⌘K is Basecamp's own search, so no project switcher
    // shortcut.) Only while LocoBrain is the visible app.
    Shortcut {
        sequences: [StandardKey.New]
        enabled: root.visible && appStore.ready && appStore.projects.length > 0
        onActivated: appStore.newChat()
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: root.visible && appStore.ready
        onActivated: newProjectDialog.openWith("")
    }
    Shortcut {
        sequence: "Esc"
        enabled: root.visible && appStore.answering
        onActivated: appStore.stop()
    }

    // QML has no clipboard API: copy through an invisible TextEdit.
    function copyText(text, message) {
        clipboard.text = text
        clipboard.selectAll()
        clipboard.copy()
        clipboard.text = ""
        toast.show(message || "Copied to clipboard", false)
    }
    TextEdit { id: clipboard; visible: false; textFormat: TextEdit.PlainText }

    TextPromptDialog {
        id: renameChatDialog
        theme: appTheme
        title: "Rename chat"
        label: "Chat name"
        confirmText: "Rename"
        maxLength: 120
        onSubmitted: function (text) {
            if (!appStore.conversation) { renameChatDialog.close(); return }
            appStore.renameChat(appStore.conversation.id, text, function (ok, err) { if (ok) renameChatDialog.close(); else renameChatDialog.error = err })
        }
    }

    ConfirmDialog {
        id: deleteChatDialog
        theme: appTheme
        title: appStore.conversation && appStore.conversation.title ? "Delete “" + appStore.conversation.title + "”?" : "Delete this chat?"
        message: "This deletes the chat and its messages from this device. It can't be undone."
        confirmText: "Delete chat"
        onConfirmed: if (appStore.conversation) appStore.deleteChat(appStore.conversation.id)
    }

    ConfirmDialog {
        id: deleteDialog
        theme: appTheme
        title: appStore.currentProject ? "Delete “" + appStore.currentProject.name + "”?" : "Delete project?"
        message: "This deletes the project and all its chats from this device. It can't be undone."
        confirmText: "Delete project"
        onConfirmed: if (appStore.currentProject) appStore.deleteProject(appStore.currentProject.id)
    }

    // ── Memory (2.1) ─────────────────────────────────────────────────────────
    ImportFolderDialog { id: importDialog; theme: appTheme; store: appStore }

    NoteDialog {
        id: noteDialog
        theme: appTheme
        onSubmitted: function (sourceId, title, body) {
            var done = function (ok, err) { if (ok) noteDialog.close(); else noteDialog.error = err }
            if (sourceId) appStore.updateNote(sourceId, title, body, done)
            else appStore.addNote(title, body, done)
        }
    }

    PassageDialog {
        id: passageDialog
        theme: appTheme
        onCopyRequested: function (text) { root.copyText(text) }
        onMapRequested: function (sourceId) { appStore.openMap(sourceId) }
    }

    // Remember this / edit a fact (2.3): one sentence, up to 500 characters.
    TextPromptDialog {
        id: factDialog
        property string factId: ""
        function openFor(id, text) {
            factId = id
            title = id ? "Edit fact" : "Remember this"
            confirmText = id ? "Save" : "Remember"
            var t = String(text || "").replace(/\s+/g, " ").trim()
            openWith(t.length > 500 ? t.slice(0, 497) + "…" : t)
        }
        theme: appTheme
        label: "Fact"
        placeholder: "e.g. Releases are tagged from main"
        maxLength: 500
        onSubmitted: function (text) {
            var done = function (ok, err) { if (ok) factDialog.close(); else factDialog.error = err }
            if (factId) appStore.updateFact(factId, text, done)
            else appStore.addFact(text, done)
        }
    }

    ConfirmDialog {
        id: deleteSourceDialog
        property var source: null
        theme: appTheme
        title: source ? "Remove “" + source.title + "” from memory?" : "Remove from memory?"
        message: source && source.kind === "folder"
                 ? "LocoBrain forgets what it read from this folder. The folder itself on your disk isn't touched. You can import it again later."
                 : "This deletes the note from this device. It can't be undone."
        confirmText: "Remove"
        onConfirmed: if (source) appStore.deleteSource(source.id)
    }
}

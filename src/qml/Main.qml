// LocoBrain: app shell (approved design, docs/DEVELOPMENT.md §6).
//
// Sidebar on the left; Welcome, Project or Settings on the right. All data
// flows through Store.qml; the backend is LocoBrain's C++ replica
// (src/locobrain.rep), reached with logos.module("locobrain").

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    Theme { id: appTheme }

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
        appStore.checkGateway()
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
                anchors.fill: parent
                visible: appStore.page === "home" || (appStore.page === "project" && !appStore.currentProject)
                store: appStore; theme: appTheme
                onNewProjectRequested: newProjectDialog.openWith("")
            }
            ProjectPage {
                anchors.fill: parent
                visible: appStore.page === "project" && !!appStore.currentProject
                store: appStore; theme: appTheme
                project: appStore.currentProject
                onRenameRequested: renameDialog.openWith(appStore.currentProject ? appStore.currentProject.name : "")
                onDeleteRequested: deleteDialog.open()
            }
            SettingsPage {
                anchors.fill: parent
                visible: appStore.page === "settings"
                store: appStore; theme: appTheme
            }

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

    // Startup / failure overlay: until the backend reports ready.
    Rectangle {
        anchors.fill: parent
        visible: !appStore.ready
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

    ConfirmDialog {
        id: deleteDialog
        theme: appTheme
        title: appStore.currentProject ? "Delete “" + appStore.currentProject.name + "”?" : "Delete project?"
        message: "This deletes the project and all its chats from this device. It can't be undone."
        confirmText: "Delete project"
        onConfirmed: if (appStore.currentProject) appStore.deleteProject(appStore.currentProject.id)
    }
}

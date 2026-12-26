pragma Singleton
import QtQuick
import models 1.0

// Façade applicative entre les écrans QML et les bridges C++ (Accounts, MessagingBridge).
QtObject {
    id: bridge

    // --- Compte (modèles TModeler User et Profile, via le singleton Accounts) ---
    property var user: null          // { id, name, bio, joinedAt, ... } ou null
    property string lastError: ""    // dernier message d'erreur, à afficher dans les écrans
    property var directory: []       // annuaire : { id, name, bio, joinedAt }

    function _setUser(id) {
        var p = Accounts.getProfile(id)
        user = (p && p.id !== undefined) ? p : null
        refreshDirectory()
        reload()
        return user
    }
    function refreshDirectory() {
        if (!Accounts.currentUserId || Accounts.currentUserId <= 0) {
            directory = []
            return
        }
        directory = Accounts.searchUsers("")
    }

    function restoreSession() {
        var restored = Accounts.restoreSession()
        if (!restored) {
            user = null
            conversations = []
            messages = []
            directory = []
            return null
        }
        return _setUser(Accounts.currentUserId)
    }

    // Retourne l'utilisateur connecté, ou null (message dans lastError).
    function login(identifier, password) {
        var r = Accounts.login(identifier, password)
        lastError = r.ok ? "" : r.error
        return r.ok ? _setUser(r.userId) : null
    }

    // L'identifiant saisi est un e-mail s'il contient "@", sinon un téléphone.
    function register(name, identifier, password) {
        var id = identifier.trim()
        var isEmail = id.indexOf("@") >= 0
        var r = Accounts.registerUser(name, isEmail ? id : "", isEmail ? "" : id, password)
        lastError = r.ok ? "" : r.error
        return r.ok ? _setUser(r.userId) : null
    }

    function logout() {
        Accounts.logout()
        user = null
        conversations = []
        messages = []
        directory = []
    }

    // --- Messagerie persistée dans SQLite ---
    readonly property int me: user ? user.id : 0
    property var db: MessagingBridge
    property var conversations: []
    property var messages: []

    // Ne pas charger les données avant restoreSession() / login().
    property Connections _accountSignals: Connections {
        target: Accounts

        function onProfileUpdated(userId) {
            if (!Accounts.currentUserId || Accounts.currentUserId <= 0)
                return
            if (userId === bridge.me) {
                var p = Accounts.getProfile(userId)
                user = (p && p.id !== undefined) ? p : null
            }
            refreshDirectory()
        }
    }

    // Actualisation unique et centralisée pilotée par les signaux C++ de messagerie.
    property Connections _messagingSignals: Connections {
        target: MessagingBridge

        function onConversationsChanged() {
            bridge.conversations = db.loadConversations()
        }

        function onMessagesChanged() {
            bridge.messages = db.loadMessages()
        }
    }

    function reload() {
        if (!db.currentUserId || db.currentUserId <= 0) {
            conversations = []
            messages = []
            return
        }
        conversations = db.loadConversations()
        messages = db.loadMessages()
    }

    function messagesOf(conversationId) {
        return messages.filter(function (m) { return m.conversationId === conversationId })
    }

    function searchMessages(query) {
        return db.searchMessages(query || "")
    }

    function lastMessage(conversationId) {
        var list = messagesOf(conversationId).filter(function (m) { return !m.deleted })
        return list.length ? list[list.length - 1] : null
    }

    function send(conversationId, text, replyToId) {
        var me = db.currentUserId
        if (!me || me <= 0) {
            lastError = "Vous devez être connecté pour envoyer un message."
            return false
        }

        var ok = db.addMessage(conversationId, me, text.trim(), replyToId || 0)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function sendAttachment(conversationId, filePath, caption) {
        var id = db.sendAttachment(conversationId, filePath || "", caption || "")
        lastError = id > 0 ? "" : db.lastError
        return id
    }


    function edit(id, text) {
        var ok = db.editMessage(id, text)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function remove(id) {
        var ok = db.removeMessage(id)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function react(id, emoji) {
        var ok = db.reactMessage(id, emoji)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function markRead(id) {
        var ok = db.markRead(id)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function markUnread(id) {
        var ok = db.markUnread(id)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function refreshConversation(id) {
        // Recharge les données persistées depuis TModeler.
        reload()
    }

    function setPinned(id, v) {
        var ok = db.setConvFlag(id, "pinned", v)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function setMuted(id, v) {
        var ok = db.setConvFlag(id, "muted", v)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function setArchived(id, v) {
        var ok = db.setConvFlag(id, "archived", v)
        lastError = ok ? "" : db.lastError
        return ok
    }

    function createConversation(title) {
        return db.createConversation(title)
    }

    // Ouvre (ou réutilise) une conversation directe à partir de l'identifiant du destinataire.
    function createDirectConversation(targetUserId) {
        var me = db.currentUserId
        if (!me || me <= 0) {
            lastError = "Vous devez être connecté pour ouvrir une conversation."
            return 0
        }

        var uid = Number(targetUserId)
        if (!isFinite(uid) || uid <= 0 || Math.floor(uid) !== uid) {
            lastError = "Destinataire invalide."
            return 0
        }

        var id = db.createDirectConversation(uid)
        lastError = id > 0 ? "" : db.lastError
        return id
    }

    function createGroup(name, description, memberIds) {
        var id = db.createGroup(name, description, memberIds)
        lastError = db.lastError
        return id
    }

    function createChannel(name, description, isPublic) {
        var id = db.createChannel(name, description, isPublic)
        lastError = db.lastError
        return id
    }

    function groupMembers(id) {
        return db.groupMembers(id)
    }

    function addConversationMember(id, userId) {
        var ok = db.addConversationMember(id, userId)
        lastError = db.lastError
        return ok
    }

    function removeConversationMember(id, userId) {
        var ok = db.removeConversationMember(id, userId)
        lastError = db.lastError
        return ok
    }

    function setMemberRole(id, userId, role) {
        var ok = db.setMemberRole(id, userId, role)
        lastError = db.lastError
        return ok
    }

    function leaveConversation(id) {
        var ok = db.leaveConversation(id)
        lastError = db.lastError
        return ok
    }

    function removeConversationFromMyList(id) {
        var ok = db.removeConversationFromMyList(id)
        lastError = db.lastError
        return ok
    }

    function deleteConversation(id) {
        var ok = db.deleteConversation(id)
        lastError = db.lastError
        return ok
    }

    function transferOwnership(id, newOwnerId) {
        var ok = db.transferOwnership(id, newOwnerId)
        lastError = db.lastError
        return ok
    }

    function joinByInvite(code) {
        var id = db.joinByInvite(code)
        lastError = db.lastError
        return id
    }

    function updateConversationInfo(id, name, description, adminsOnly) {
        var ok = db.updateConversationInfo(id, name, description, adminsOnly)
        lastError = db.lastError
        return ok
    }

    // --- Gestion des utilisateurs (M1 SI, module 1) ---
    function users(query) {
        if (!Accounts.currentUserId || Accounts.currentUserId <= 0)
            return []
        return Accounts.searchUsers(query || "")
    }

    function userById(id) {
            if (user && user.id === id) return user
            for (var i = 0; i < directory.length; i++)
                if (directory[i].id === id) return directory[i]
            return null
    }

    function updateProfile(name, bio, avatarPath) {
    if (!user) return false

    var selectedAvatar = avatarPath !== undefined
                         ? avatarPath
                         : (user.avatar || "")

    var r = Accounts.updateProfile(
        name,
        bio,
        user.location || "",
        selectedAvatar,
        user.visibility || "public"
    )

    lastError = r.ok ? "" : r.error

    if (r.ok)
        _setUser(user.id)

    return r.ok
        }
    // Désactivation du compte (suppression logique) : il disparaît des recherches.
    function deleteAccount() {
        var r = Accounts.deactivateAccount()
        lastError = r.ok ? "" : r.error
        if (r.ok) {
            user = null
            conversations = []
            messages = []
            directory = []
        }
        return r.ok
    }

}
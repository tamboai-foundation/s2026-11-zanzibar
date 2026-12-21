pragma Singleton
import QtQuick
import models 1.0

// Pont UI <-> SQLite pour le lot Conversations & Messages (Module 2)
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
    function refreshDirectory() { directory = Accounts.searchUsers("") }

    function restoreSession() { return user }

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
    }

    // --- Messagerie persistée dans SQLite ---
    readonly property int me: user ? user.id : 0
    property var db: MessagingBridge
    property var conversations: []
    property var messages: []

    Component.onCompleted: { reload(); refreshDirectory() }

    function reload() {
        conversations = db.loadConversations()
        messages = db.loadMessages()
    }

    function messagesOf(conversationId) {
        return messages.filter(function (m) { return m.conversationId === conversationId })
    }

    function lastMessage(conversationId) {
        var list = messagesOf(conversationId).filter(function (m) { return !m.deleted })
        return list.length ? list[list.length - 1] : null
    }

    function _add(conversationId, authorId, text, replyToId) {
        db.addMessage(conversationId, authorId, text, replyToId || 0)
        messages = db.loadMessages()
    }

    function send(conversationId, text, replyToId) {
        var me = db.currentUserId
        if (!me || me <= 0) {
            console.error("Impossible d'envoyer : aucun utilisateur connecté.")
            return
        }

        _add(conversationId, me, text.trim(), replyToId || 0)
        reload()
    }


    function edit(id, text) {
        db.editMessage(id, text)
        messages = db.loadMessages()
    }

    function remove(id) {
        db.removeMessage(id)
        messages = db.loadMessages()
    }

    function react(id, emoji) {
        db.reactMessage(id, emoji)
        messages = db.loadMessages()
    }

    function markRead(id) {
        db.markRead(id)
        conversations = db.loadConversations()
    }

    function markUnread(id) {
        db.markUnread(id)
        conversations = db.loadConversations()
    }

    function refreshConversation(id) {
        // Recharge les données persistées depuis TModeler.
        reload()
    }

    function setPinned(id, v) {
        db.setConvFlag(id, "pinned", v)
        conversations = db.loadConversations()
    }

    function setMuted(id, v) {
        db.setConvFlag(id, "muted", v)
        conversations = db.loadConversations()
    }

    function setArchived(id, v) {
        db.setConvFlag(id, "archived", v)
        conversations = db.loadConversations()
    }

    function createConversation(title) {
        var id = db.createConversation(title)
        reload()
        return id
    }

    function createGroup(name, description, memberIds) {
        var id = db.createGroup(name, description, memberIds)
        lastError = db.lastError
        reload()
        return id
    }

    function createChannel(name, description, isPublic) {
        var id = db.createChannel(name, description, isPublic)
        lastError = db.lastError
        reload()
        return id
    }

    function groupMembers(id) {
        return db.groupMembers(id)
    }

    function addConversationMember(id, userId) {
        var ok = db.addConversationMember(id, userId)
        lastError = db.lastError
        reload()
        return ok
    }

    function removeConversationMember(id, userId) {
        var ok = db.removeConversationMember(id, userId)
        lastError = db.lastError
        reload()
        return ok
    }

    function setMemberRole(id, userId, role) {
        var ok = db.setMemberRole(id, userId, role)
        lastError = db.lastError
        reload()
        return ok
    }

    function leaveConversation(id) {
        var ok = db.leaveConversation(id)
        lastError = db.lastError
        reload()
        return ok
    }

    function joinByInvite(code) {
        var id = db.joinByInvite(code)
        lastError = db.lastError
        reload()
        return id
    }

    function updateConversationInfo(id, name, description, adminsOnly) {
        var ok = db.updateConversationInfo(id, name, description, adminsOnly)
        lastError = db.lastError
        reload()
        return ok
    }

    // --- Gestion des utilisateurs (M1 SI, module 1) ---
    function users(query) { return Accounts.searchUsers(query || "") }

    function userById(id) {
            if (user && user.id === id) return user
            for (var i = 0; i < directory.length; i++)
                if (directory[i].id === id) return directory[i]
            return null
    }

    function timeAgo(t) {
        var s = Math.max(1, Math.round((Date.now() - t) / 1000))
        if (s < 60) return "à l'instant"
        if (s < 3600) return "il y a " + Math.round(s / 60) + " min"
        if (s < 86400) return "il y a " + Math.round(s / 3600) + " h"
        return "il y a " + Math.round(s / 86400) + " j"
    }
    function authorName(id) { var u = userById(id); return u ? u.name : "Utilisateur" }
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
           if (r.ok) { user = null; refreshDirectory() }
       }

    // --- Publications vidéo (M1 SI, module 3) ---
    property var posts: {
        var now = Date.now()
        return [
            { id: 1001, authorId: 2, caption: "Ma première application de messagerie, étape par étape ✨", mediaPath: "", time: now - 3600000, edited: false, likes: [3, 4, 5] },
            { id: 1002, authorId: 3, caption: "Un petit tour dans les coulisses de notre équipe 🎬", mediaPath: "", time: now - 7200000, edited: false, likes: [2] },
            { id: 1003, authorId: 4, caption: "Astuce du jour : tester chaque écran avant de le montrer.", mediaPath: "", time: now - 20000000, edited: false, likes: [2, 3, 5, 6] },
            { id: 1004, authorId: 5, caption: "Pourquoi on chiffre les messages ? Explication en 30 secondes.", mediaPath: "", time: now - 90000000, edited: false, likes: [] },
            { id: 1005, authorId: 6, caption: "Bienvenue sur NGoma 👋", mediaPath: "", time: now - 180000000, edited: false, likes: [2, 3] }
        ]
    }
    property var comments: {
        var now = Date.now()
        return [
            { id: 2001, postId: 1001, authorId: 3, text: "Bravo, très clair !", time: now - 3000000, parentId: 0, edited: false, deleted: false, likes: [] },
            { id: 2002, postId: 1001, authorId: 4, text: "Merci pour le partage 🙏", time: now - 2800000, parentId: 0, edited: false, deleted: false, likes: [] },
            { id: 2003, postId: 1001, authorId: 2, text: "Merci Kofi !", time: now - 2500000, parentId: 2001, edited: false, deleted: false, likes: [] }
        ]
    }
    property int nextPostId: 3000

    function feed() { return posts.slice().sort(function (a, b) { return b.time - a.time }) }
    function userPosts(userId) { return feed().filter(function (p) { return p.authorId === userId }) }
    function publish(caption, mediaPath) {
        posts = posts.concat([{ id: nextPostId++, authorId: me, caption: caption.trim(), mediaPath: mediaPath || "", time: Date.now(), edited: false, likes: [] }])
    }
    function _patchPost(id, f) { posts = posts.map(function (p) { return p.id === id ? f(p) : p }) }
    function editPost(id, caption) {
        _patchPost(id, function (p) { return Object.assign({}, p, { caption: caption.trim(), edited: true }) })
    }
    function removePost(id) {
        posts = posts.filter(function (p) { return p.id !== id })
        comments = comments.filter(function (c) { return c.postId !== id })
    }
    function _toggle(list, id) {
        return list.indexOf(id) >= 0 ? list.filter(function (x) { return x !== id }) : list.concat([id])
    }
    function toggleLike(id) { _patchPost(id, function (p) { return Object.assign({}, p, { likes: _toggle(p.likes, me) }) }) }

    function commentsOf(postId) {
        return comments.filter(function (c) { return c.postId === postId }).sort(function (a, b) { return a.time - b.time })
    }
    function commentCount(postId) {
        return comments.filter(function (c) { return c.postId === postId && !c.deleted }).length
    }
    function addComment(postId, text, parentId) {
        comments = comments.concat([{ id: nextPostId++, postId: postId, authorId: me, text: text.trim(), time: Date.now(),
                                      parentId: parentId || 0, edited: false, deleted: false, likes: [] }])
    }
    function _patchComment(id, f) { comments = comments.map(function (c) { return c.id === id ? f(c) : c }) }
    function editComment(id, text) { _patchComment(id, function (c) { return Object.assign({}, c, { text: text.trim(), edited: true }) }) }
    function removeComment(id) { _patchComment(id, function (c) { return Object.assign({}, c, { text: "", deleted: true }) }) }
    function toggleCommentLike(id) { _patchComment(id, function (c) { return Object.assign({}, c, { likes: _toggle(c.likes, me) }) }) }


    function deleteConversation(conversationId) {
        return MessagingBridge.deleteConversation(conversationId)
    }

}
#ifndef PUBLICATIONS_MODELS_HPP
#define PUBLICATIONS_MODELS_HPP

#include <model/TModel.hpp>

// Publication
class Post : public TModel<Post> {
    TM_SCHEMA(Post, "ngoma.models",
              TF(authorId), TF(caption), TF(mediaPath),
              TF(time), TF(edited))
    IntField authorId;
    TextField caption;
    TextField mediaPath;
    TimeField time;
    BoolField edited;
};

// Commentaire, avec possibilité de réponse à un autre commentaire.
class Comment : public TModel<Comment> {
    TM_SCHEMA(Comment, "ngoma.models",
              TF(postId), TF(authorId), TF(parentId),
              TF(text), TF(time), TF(edited), TF(deleted))
    IntField postId;
    IntField authorId;
    IntField parentId;
    TextField text;
    TimeField time;
    BoolField edited;
    BoolField deleted;
};

// Réaction à une publication.
class PostLike : public TModel<PostLike> {
    TM_SCHEMA(PostLike, "ngoma.models",
              TF(postId), TF(userId), TF(time))
    IntField postId;
    IntField userId;
    TimeField time;
};

// Réaction à un commentaire.
class CommentLike : public TModel<CommentLike> {
    TM_SCHEMA(CommentLike, "ngoma.models",
              TF(commentId), TF(userId), TF(time))
    IntField commentId;
    IntField userId;
    TimeField time;
};

#endif // PUBLICATIONS_MODELS_HPP

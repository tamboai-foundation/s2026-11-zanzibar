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
    FloatField time;
    BoolField edited;
};

// Commentaire ou réponse
class Comment : public TModel<Comment> {
    TM_SCHEMA(Comment, "ngoma.models",
              TF(postId), TF(authorId), TF(parentId),
              TF(text), TF(time), TF(edited), TF(deleted))

    IntField postId;
    IntField authorId;
    IntField parentId;
    TextField text;
    FloatField time;
    BoolField edited;
    BoolField deleted;
};

// J'aime d'une publication
class PostLike : public TModel<PostLike> {
    TM_SCHEMA(PostLike, "ngoma.models",
              TF(postId), TF(userId), TF(time))

    IntField postId;
    IntField userId;
    FloatField time;
};

// J'aime d'un commentaire
class CommentLike : public TModel<CommentLike> {
    TM_SCHEMA(CommentLike, "ngoma.models",
              TF(commentId), TF(userId), TF(time))

    IntField commentId;
    IntField userId;
    FloatField time;
};

#endif // PUBLICATIONS_MODELS_HPP

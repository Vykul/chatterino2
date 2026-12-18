// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/splits/SplitContainer.hpp"

namespace chatterino {

struct SplitContainer::Node final : public std::enable_shared_from_this<Node> {
    Node();
    Node(Split *_split, Node *_parent);

    /**
     * @exposeenum c2.SplitContainerNodeType
     */
    enum class Type {
        EmptyRoot,
        Split,
        VerticalContainer,
        HorizontalContainer,
    };

    Type getType() const;
    Split *getSplit() const;                                  // Leaf
    Node *getParent() const;                                  // Base
    qreal getHorizontalFlex() const;                          // Leaf?
    qreal getVerticalFlex() const;                            // Leaf?
    const std::vector<std::shared_ptr<Node>> &getChildren();  // Container

private:
    bool isOrContainsNode(Node *_node);            // Base Virtual
    Node *findNodeContainingSplit(Split *_split);  // Container
    void insertSplitRelative(Split *_split,
                             SplitDirection _direction);  // Container
    void nestSplitIntoCollection(Split *_split,
                                 SplitDirection _direction);  // Container
    void insertNextToThis(Split *_split,
                          SplitDirection _direction);  // Container
    void setSplit(Split *_split);                      // Leaf
    Position releaseSplit();                           // Container
    qreal getFlex(bool isVertical);                    // Leaf?
    qreal getSize(bool isVertical);                    // Leaf?
    qreal getChildrensTotalFlex(bool isVertical);      // Container
    void layout(bool addSpacing, float _scale,         // Container
                std::vector<DropRect> &dropRects_,
                std::vector<ResizeRect> &resizeRects);

    // Clamps the flex values ensuring they're never below 0
    void clamp();  // Leaf?

    static Type toContainerType(SplitDirection _dir);

    Type
        type_;  // Unnecessary? Maybe only have a type for containers to avoid multiple classes
    Split *split_;                                 // Leaf
    Node *preferedFocusTarget_{};                  // Container?
    Node *parent_;                                 // Base
    QRectF geometry_;                              // Leaf?
    qreal flexH_ = 1;                              // Leaf?
    qreal flexV_ = 1;                              // Leaf?
    std::vector<std::shared_ptr<Node>> children_;  // Container

    friend class SplitContainer;
};

}  // namespace chatterino

// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/splits/SplitContainerNodes.hpp"

#include "widgets/splits/Split.hpp"

namespace chatterino {

//
// NodeBase
//

SplitContainer::ContainerNode *SplitContainer::NodeBase::parent() const
{
    return this->parent_;
}

bool SplitContainer::NodeBase::isOrContainsNode(
    const NodeBase *const node) const
{
    return this == node;
}

SplitContainer::NodeBase::NodeBase()
    : parent_(nullptr)
{
}

SplitContainer::NodeBase::NodeBase(ContainerNode *const parent)
    : parent_(parent)
{
}

//
// ContainerNode
//

SplitContainer::ContainerNode::ContainerNode()
    : NodeBase()
    , preferredFocusTarget_(nullptr)
{
}

SplitContainer::ContainerNode::ContainerNode(ContainerNode *const parent)
    : NodeBase(parent)
    , preferredFocusTarget_(nullptr)
{
}

SplitContainer::ContainerNode::ContainerNode(ContainerNode &&other) noexcept
    : NodeBase(other.parent_)
    , preferredFocusTarget_(other.preferredFocusTarget_)
    , axis_(other.axis_)
    , children_(std::move(other.children_))
    , flexWeights_(std::move(other.flexWeights_))
{
    /* Initialize members */
    for (const auto &node : this->children_)
    {
        node->parent_ = this;
    }

    /* Set state of other */
    other.parent_ = nullptr;
    other.preferredFocusTarget_ = nullptr;
    // axis_ is meaningless without children. It will be updated if 'other' has continued use.
    other.children_.clear();
    other.flexWeights_.clear();
}

const std::vector<std::shared_ptr<SplitContainer::NodeBase>> &
    SplitContainer::ContainerNode::children() const
{
    return this->children_;
}

qreal SplitContainer::ContainerNode::getChildrensTotalFlex() const
{
    return std::accumulate(this->flexWeights_.begin(), this->flexWeights_.end(),
                           static_cast<qreal>(0));
}

bool SplitContainer::ContainerNode::isContainer() const
{
    return true;
}

bool SplitContainer::ContainerNode::isParallel(
    const SplitDirection direction) const
{
    if (this->axis_ == WidgetAxis::Horizontal)
    {
        if (direction == SplitDirection::Left ||
            direction == SplitDirection::Right)
        {
            return true;
        }
    }
    else if (this->axis_ == WidgetAxis::Vertical)
    {
        if (direction == SplitDirection::Above ||
            direction == SplitDirection::Below)
        {
            return true;
        }
    }
    return false;
}

bool SplitContainer::ContainerNode::isVertical() const
{
    return SplitContainer::isVertical(this->axis_);
}

std::optional<const SplitContainer::ContainerNodeResizeView>
    SplitContainer::ContainerNode::createResizeView(const size_t nodeIndex)
{
    if (nodeIndex < this->children_.size() && nodeIndex > 0)
    {
        const QRect sourceArea = this->children_[nodeIndex]->geometry_;
        const QRect neighborArea = this->children_[nodeIndex - 1]->geometry_;
        return {{this, nodeIndex,
                 QRect(neighborArea.topLeft(), sourceArea.bottomRight())}};
    }
    return std::nullopt;
}

void SplitContainer::ContainerNode::fetchGuiRects(QList<QRect> &rects) const
{
    for (const auto &child : this->children_)
    {
        child->fetchGuiRects(rects);
    }
}

SplitContainer::NodeBase *
    SplitContainer::ContainerNode::findNodeContainingSplit(
        const Split *const split)
{
    if (split != nullptr)
    {
        for (const auto &node : this->children_)
        {
            NodeBase *const match = node->findNodeContainingSplit(split);

            if (match != nullptr)
            {
                return match;
            }
        }
    }
    return nullptr;
}

bool SplitContainer::ContainerNode::isOrContainsNode(
    const NodeBase *const node) const
{
    if (this == node)
    {
        return true;
    }

    return std::ranges::any_of(this->children_, [node](const auto &child) {
        return child->isOrContainsNode(node);
    });
}

void SplitContainer::ContainerNode::appendSplit(Split *const split,
                                                const SplitDirection direction)
{
    auto &children = this->children_;
    if (children.empty())
    {
        children.emplace_back(std::make_shared<SplitNode>(this, split));
        this->flexWeights_.emplace_back(ContainerNode::DEFAULT_FLEX);
        return;
    }

    unsigned int index = 0;
    if (this->isParallel(direction))
    {
        // "Index = 0" handles the head-bound direction case for each axis
        if (this->isVertical())
        {
            if (direction == SplitDirection::Below)
            {
                index = children.size() - 1;
            }
        }
        else
        {
            if (direction == SplitDirection::Right)
            {
                index = children.size() - 1;
            }
        }
    }
    else
    {
        // children[children.size()] will be used as the entry point for outer-boundary splitting
        index = children.size();
    }

    this->insertSplit(split, direction, index);
}

void SplitContainer::ContainerNode::insertSplit(Split *const split,
                                                const SplitDirection direction,
                                                const NodeBase *const relNode)
{
    auto &children = this->children_;
    if (children.empty())
    {
        children.emplace_back(std::make_shared<SplitNode>(this, split));
        this->flexWeights_.emplace_back(ContainerNode::DEFAULT_FLEX);
        return;
    }

    unsigned int relNodeIndex = 0;
    for (const auto &node : children)
    {
        if (relNode == node.get())
        {
            break;
        }
        ++relNodeIndex;
    }
    this->insertSplit(split, direction, relNodeIndex);
}

void SplitContainer::ContainerNode::flattenChild(
    ContainerNode *const subcontainer)
{
    const auto iter =
        std::ranges::find_if(this->children_, [subcontainer](const auto &node) {
            return subcontainer == node.get();
        });
    if (iter == this->children_.end() || subcontainer->children_.size() != 1)
    {
        return;
    }

    /* Create a shared pointer to prevent subcontainer from being destroyed when reassigning our child through iterator */
    const std::shared_ptr<NodeBase> anchor = *iter;

    /* Substitute subcontainer with its only child */
    *iter = std::move(subcontainer->children_.back());
    (*iter)->parent_ = this;

    subcontainer->parent_ = nullptr;
    subcontainer->preferredFocusTarget_ = nullptr;
    subcontainer->children_.clear();
    subcontainer->flexWeights_.clear();
}

SplitContainer::TreePosition::RelativeNode
    SplitContainer::ContainerNode::releaseSplit(Split *const split)
{
    if (split == nullptr || this->children_.empty())
    {
        return {};
    }

    const NodeBase *const match = this->findNodeContainingSplit(split);
    if (match == nullptr)
    {
        return {};
    }

    ContainerNode *container = match->parent_;
    auto &flexWeights = container->flexWeights_;
    assert(container != nullptr);

    auto &children = container->children_;
    if (children.size() == 1)
    {
        children.pop_back();
        flexWeights.pop_back();

        // Parameterized initializer list to document intent
        return {{DEFAULT_SPLIT_DIRECTION}, nullptr};
    }

    TreePosition::RelativeNode position;
    const auto iter = std::ranges::find_if(children, [match](const auto &node) {
        return match == node.get();
    });
    const bool splitIsTail = iter == children.end() - 1;

    if (children.size() == 2)
    {
        if (splitIsTail)
        {
            children.pop_back();
            flexWeights.pop_back();
        }
        else
        {
            children.erase(children.begin());
            flexWeights.erase(flexWeights.begin());
        }

        bool newContainerIsVertical = false;

        /* Container is a subcontainer; must flatten container. Delegate to its parent. */
        if (auto *supercontainer = container->parent_)
        {
            position.node_ = children.back().get();
            newContainerIsVertical = supercontainer->isVertical();

            supercontainer->flattenChild(container);
            // TODO: If container's only child was a subcontainer, then its axis
            //    would be parallel to supercontainer's. Subcontainer should also be
            //    flattened since it would be redundant. E.g., Horizontal supercontainer,
            //    with vertical container, with only-child horizontal subcontainer.
            //    After flattening container, supercontainer now holds the horizontal
            //    subcontainer in container's old position.
            //
            //    However, the current function of Node::releaseSplit does not do this.
            //    This function will mirror that during development and testing
            //    for the refactor. Such functionality will be added after.
        }
        /* Container is root */
        else
        {
            /* Supplant subcontainer's state */
            if (children.back()->isContainer())
            {
                auto subcontainer =
                    std::dynamic_pointer_cast<ContainerNode>(children.back());
                assert(subcontainer != nullptr);

                /* Set new state */
                container->axis_ = subcontainer->axis_;
                container->preferredFocusTarget_ =
                    subcontainer->preferredFocusTarget_;
                container->children_ = std::move(subcontainer->children_);
                container->flexWeights_ = std::move(subcontainer->flexWeights_);
                for (const auto &node : container->children_)
                {
                    node->parent_ = container;
                }

                newContainerIsVertical = container->isVertical();
                position.node_ = container;

                /* Set state of subcontainer */
                subcontainer->parent_ = nullptr;
                subcontainer->preferredFocusTarget_ = nullptr;
                // axis_ is meaningless without children. It will be updated if 'subcontainer' has continued use.
                subcontainer->children_.clear();
                subcontainer->flexWeights_.clear();
            }
        }
        if (splitIsTail)
        {
            position.direction = newContainerIsVertical ? SplitDirection::Right
                                                        : SplitDirection::Below;
        }
        else
        {
            position.direction = newContainerIsVertical ? SplitDirection::Left
                                                        : SplitDirection::Above;
        }
    }
    /* Size > 2; Only remove the split. */
    else
    {
        /* Remove from tail. */
        if (splitIsTail)
        {
            children.pop_back();
            flexWeights.pop_back();

            position.direction = container->isVertical()
                                     ? SplitDirection::Below
                                     : SplitDirection::Right;
            position.node_ = children.back().get();
        }
        else
        {
            position.direction = container->isVertical() ? SplitDirection::Above
                                                         : SplitDirection::Left;
            position.node_ = std::next(iter)->get();

            const unsigned int index = iter - children.begin();
            children.erase(iter);
            flexWeights.erase(flexWeights.begin() + index);
        }
    }
    return position;
}

void SplitContainer::ContainerNode::clamp()
{
    for (qreal &flex : this->flexWeights_)
    {
        flex = std::max(0.0, flex);
    }
}

void SplitContainer::ContainerNode::focusSplit() const
{
    /* Focus our preferred split */
    const auto nodeIter = std::ranges::find_if(
        this->children_,
        // NOTE: overkill but want to test constifying everything; copy makes const pointer
        [target = static_cast<const NodeBase *>(this->preferredFocusTarget_)](
            const auto &other) {
            return target == other.get();
        });

    if (nodeIter != this->children_.end())
    {
        (*nodeIter)->focusSplit();
    }
    else
    {
        /* Default to head child */
        this->children_.front()->focusSplit();
    }
}

// TODO: change to axis parameter
qreal SplitContainer::ContainerNode::size(const bool isVertical) const
{
    return isVertical ? this->geometry_.height() : this->geometry_.width();
}

void SplitContainer::ContainerNode::layout(
    const QRect &allottedArea, const float scale, const bool addSpacing,
    std::vector<DropRectPoly> &containerDropRects,
    std::vector<DropRectPoly> &splitDropRects,
    std::vector<ResizeHandleKit> &resizeKits)
{
    // TODO: resolve creating appendages when only 1 split
    const auto &children = this->children_;

    if (children.empty())
    {
        return;
    }

    this->geometry_ = allottedArea;
    this->clamp();
    const bool isVertical = this->isVertical();

    // Work with a QRectF copy to use right() and bottom(); these functions differ in QRect
    // Nodes rect does not contain this container's appendages
    QRectF nodesRectF = this->geometry_;
    if (addSpacing)
    {
        // DropRects embody QRects, qRound to achieve better pixel-alignment precision similar to QRectF
        const int offset = qRound(std::min<qreal>(
            this->size(!isVertical) * 0.1, static_cast<qreal>(scale * 24)));

        /* Create outer-boundary DropRects for this container */
        if (isVertical)
        {
            // Left
            containerDropRects.emplace_back(
                QRect(nodesRectF.left(), nodesRectF.top(), offset,
                      nodesRectF.height()),
                TreePosition::RelativeNode{{SplitDirection::Left}, this});

            // Right
            containerDropRects.emplace_back(
                QRect(nodesRectF.right() - offset, nodesRectF.top(), offset,
                      nodesRectF.height()),
                TreePosition::RelativeNode{{SplitDirection::Right}, this});

            /* Shrink nodes rect to fit between our outer-boundary DropRects */
            nodesRectF.setLeft(nodesRectF.left() + offset);
            nodesRectF.setRight(nodesRectF.right() - offset);
        }
        else
        {
            // Above
            containerDropRects.emplace_back(
                QRect(nodesRectF.left(), nodesRectF.top(), nodesRectF.width(),
                      offset),
                TreePosition::RelativeNode{{SplitDirection::Above}, this});

            // Below
            containerDropRects.emplace_back(
                QRect(nodesRectF.left(), nodesRectF.bottom() - offset,
                      nodesRectF.width(), offset),
                TreePosition::RelativeNode{{SplitDirection::Below}, this});

            /* Shrink nodes rect to fit between our outer-boundary DropRects */
            nodesRectF.setTop(nodesRectF.top() + offset);
            nodesRectF.setBottom(nodesRectF.bottom() - offset);
        }
    }

    /* Layout our children */
    // NOTE: Shouldn't the minimum be DEFAULT_FLEX, since children.size() > 0 ? and cant i just do children.size()?
    const qreal totalFlex =
        std::max<qreal>(0.0001, this->getChildrensTotalFlex());
    const qreal defaultLength =
        (isVertical ? nodesRectF.height() : nodesRectF.width()) / totalFlex;
    const qreal minSize(48 * scale);

    qreal totalSize = 0;
    for (const auto &childFlex : this->flexWeights_)
    {
        // TODO: remove this int-cast truncation bug; using to mirror old structure code
        totalSize =
            int(totalSize) +
            std::max<qreal>(this->size(isVertical) /
                                std::max<qreal>(0.0001, totalFlex) * childFlex,
                            minSize);
    }
    totalSize = std::max<qreal>(0.0001, totalSize);
    const qreal sizeMultiplier = this->size(isVertical) / totalSize;

    auto pos =
        static_cast<int>(isVertical ? nodesRectF.top() : nodesRectF.left());
    QRect childRect = nodesRectF.toRect();
    for (size_t i = 0; i < children.size(); ++i)
    {
        const auto &child = children.at(i);
        auto &childFlex = this->flexWeights_.at(i);
        const qreal childLength =
            std::max<qreal>(defaultLength * childFlex, minSize) *
            sizeMultiplier;

        if (isVertical)
        {
            childRect.setTop(pos);
            childRect.setHeight(childLength);
        }
        else
        {
            childRect.setLeft(pos);
            childRect.setWidth(childLength);
        }

        if (child == children.back())
        {
            childRect.setRight(nodesRectF.right() - 1);
            childRect.setBottom(nodesRectF.bottom() - 1);
        }

        child->layout(childRect, scale, addSpacing, containerDropRects,
                      splitDropRects, resizeKits);
        pos += child->size(isVertical);

        /* Add resize rects */
        if (child != children.front())
        {
            QRect r =
                isVertical
                    ? QRect(nodesRectF.left(),
                            childRect.top() - ResizeHandlePoly::BORDER_OFFSET,
                            nodesRectF.width(), ResizeHandlePoly::DEFAULT_WIDTH)
                    : QRect(childRect.left() - ResizeHandlePoly::BORDER_OFFSET,
                            nodesRectF.top(), ResizeHandlePoly::DEFAULT_WIDTH,
                            nodesRectF.height());
            // Handle will be perpendicular to this container
            WidgetAxis handleAxis = this->isVertical() ? WidgetAxis::Horizontal
                                                       : WidgetAxis::Vertical;

            resizeKits.emplace_back(r, this, i, handleAxis);
        }

        /* Normalize flex */
        childFlex = childFlex / totalFlex * children.size();
    }
}

void SplitContainer::ContainerNode::resetFlexWeights()
{
    for (qreal &flex : this->flexWeights_)
    {
        flex = ContainerNode::DEFAULT_FLEX;
    }
}

void SplitContainer::ContainerNode::setAxis(const SplitDirection direction)
{
    switch (direction)
    {
        case SplitDirection::Left:
        case SplitDirection::Right:
            this->axis_ = WidgetAxis::Horizontal;
            break;
        case SplitDirection::Above:
        case SplitDirection::Below:
            this->axis_ = WidgetAxis::Vertical;
            break;
    }
}

void SplitContainer::ContainerNode::setPreferredTargetRecursive(
    NodeBase *const node)
{
    this->preferredFocusTarget_ = node;

    if (this->parent_ != nullptr)
    {
        this->parent_->setPreferredTargetRecursive(this);
    }
}

NodeDescriptorPoly SplitContainer::ContainerNode::buildDescriptor() const
{
    ContainerNodeDescriptorPoly descriptor;
    descriptor.isVertical_ = this->axis_ == WidgetAxis::Vertical;

    descriptor.children_.reserve(this->children_.size());
    for (const auto &child : this->children_)
    {
        descriptor.children_.push_back(child->buildDescriptor());
    }

    descriptor.flexWeights_.assign_range(this->flexWeights_);

    return descriptor;
}

void SplitContainer::ContainerNode::initializeFromDescriptor(
    const NodeDescriptorPoly &descriptor, SplitContainer *const splitOwner)
{
    if (std::holds_alternative<ContainerNodeDescriptorPoly>(descriptor))
    {
        const auto &containerDescriptor =
            std::get<ContainerNodeDescriptorPoly>(descriptor);

        this->axis_ = containerDescriptor.isVertical_ ? WidgetAxis::Vertical
                                                      : WidgetAxis::Horizontal;
        this->flexWeights_.assign_range(containerDescriptor.flexWeights_);

        for (const auto &childDescriptor : containerDescriptor.children_)
        {
            if (std::holds_alternative<SplitNodeDescriptorPoly>(
                    childDescriptor))
            {
                auto splitNode = this->children_.emplace_back(
                    std::make_shared<SplitNode>(this));
                splitNode->initializeFromDescriptor(childDescriptor,
                                                    splitOwner);
            }
            else
            {
                auto subcontainerNode = this->children_.emplace_back(
                    std::make_shared<ContainerNode>(this));
                subcontainerNode->initializeFromDescriptor(childDescriptor,
                                                           splitOwner);
            }
        }
    }
}

void SplitContainer::ContainerNode::insertSplit(Split *const split,
                                                const SplitDirection direction,
                                                const unsigned int index)
{
    /* Define helper functions */
    static constexpr auto insertNode =
        [](ContainerNode *const container, Split *const split,
           const SplitDirection direction, unsigned int index) -> void {
        if (index >= container->children_.size())
        {
            return;
        }
        if (direction == SplitDirection::Right ||
            direction == SplitDirection::Below)
        {
            ++index;
        }
        container->children_.emplace(
            container->children_.begin() + index,
            std::make_shared<SplitNode>(container, split));
        container->flexWeights_.emplace(container->flexWeights_.begin() + index,
                                        ContainerNode::DEFAULT_FLEX);

        // Initialize container axis once it has multiple children
        if (container->children_.size() == 2)
        {
            container->setAxis(direction);
        }
    };

    static constexpr auto nestNode =
        [](ContainerNode *const container, Split *const split,
           const SplitDirection direction, const unsigned int index,
           const WidgetAxis newAxis) -> void {
        auto &children = container->children_;
        auto &flexWeights = container->flexWeights_;

        // children[children.size()] will be used as the entry point for outer-boundary splitting
        /* Nest container's self */
        if (index == children.size())
        {
            /* Transfer container's state to a clone */
            auto clone = std::make_shared<ContainerNode>(std::move(*container));
            clone->parent_ = container;

            /* Nest the clone in container's children and set container's new state */
            container->axis_ = newAxis;
            children.emplace_back(std::move(clone));
            flexWeights.emplace_back(ContainerNode::DEFAULT_FLEX);

            insertNode(container, split, direction, 0);
        }
        // All valid indexes will be used for intra-split splitting
        /* Nest a child of container */
        else if (index < children.size())
        {
            /* Create a new container to hold the new split and the node being split from */
            auto subcontainer = std::make_shared<ContainerNode>(container);
            subcontainer->axis_ = newAxis;

            auto &nodeToNest = children[index];
            nodeToNest->parent_ = subcontainer.get();

            /* Insert both nodes into subcontainer */
            subcontainer->children_.emplace_back(std::move(nodeToNest));
            subcontainer->flexWeights_.emplace_back(
                ContainerNode::DEFAULT_FLEX);
            insertNode(subcontainer.get(), split, direction, 0);

            /* Nest subcontainer in us by overwriting the old node position */
            children[index] = std::move(subcontainer);
        }
    };

    /* Insert new node */
    if (this->isVertical())
    {
        switch (direction)
        {
            case SplitDirection::Above:
            case SplitDirection::Below: {
                insertNode(this, split, direction, index);
                break;
            }
            case SplitDirection::Left:
            case SplitDirection::Right: {
                nestNode(this, split, direction, index, WidgetAxis::Horizontal);
                break;
            }
        }
    }
    else
    {
        switch (direction)
        {
            case SplitDirection::Left:
            case SplitDirection::Right: {
                insertNode(this, split, direction, index);
                break;
            }
            case SplitDirection::Above:
            case SplitDirection::Below: {
                nestNode(this, split, direction, index, WidgetAxis::Vertical);
                break;
            }
        }
    }
}

//
// SplitNode
//

SplitContainer::SplitNode::SplitNode(ContainerNode *const parent,
                                     Split *const split)
    : NodeBase(parent)
    , split_(split)
{
}

Split *SplitContainer::SplitNode::split() const
{
    return this->split_;
}

qreal SplitContainer::SplitNode::size(const bool isVertical) const
{
    return isVertical ? this->geometry_.height() : this->geometry_.width();
}

bool SplitContainer::SplitNode::isContainer() const
{
    return false;
}

void SplitContainer::SplitNode::fetchGuiRects(QList<QRect> &rects) const
{
    rects.push_back(this->geometry_);
}

void SplitContainer::SplitNode::focusSplit() const
{
    this->split_->setFocus(Qt::FocusReason::OtherFocusReason);
}

SplitContainer::NodeBase *SplitContainer::SplitNode::findNodeContainingSplit(
    const Split *const split)
{
    if (this->split_ && this->split_ == split)
    {
        return this;
    }
    return nullptr;
}

void SplitContainer::SplitNode::layout(
    const QRect &allottedArea, const float scale, const bool addSpacing,
    std::vector<DropRectPoly> &containerDropRects,
    std::vector<DropRectPoly> &splitDropRects,
    std::vector<ResizeHandleKit> &resizeKits)
{
    // 'this' geometry will be used for visuals like painting borders
    this->geometry_ = allottedArea;
    this->split_->setGeometry(
        this->geometry_.marginsRemoved(QMargins(1, 1, 0, 0)));

    /* Create intra-split drop rects for our split */
    const QRect &g = this->split_->geometry();

    // Left
    splitDropRects.emplace_back(
        QRect(g.left(), g.top(),
              g.width() / DropOverlayPoly::RECT_WIDTH_DIVISOR, g.height()),
        TreePosition::RelativeNode{{SplitDirection::Left}, this});

    // Right
    splitDropRects.emplace_back(
        QRect(g.right() - (g.width() / DropOverlayPoly::RECT_WIDTH_DIVISOR),
              g.top(), g.width() / DropOverlayPoly::RECT_WIDTH_DIVISOR,
              g.height()),
        TreePosition::RelativeNode{{SplitDirection::Right}, this});

    // Above
    splitDropRects.emplace_back(
        QRect(g.left(), g.top(), g.width(),
              g.height() / DropOverlayPoly::RECT_HEIGHT_DIVISOR),
        TreePosition::RelativeNode{{SplitDirection::Above}, this});

    // Below
    splitDropRects.emplace_back(
        QRect(g.left(),
              g.bottom() - (g.height() / DropOverlayPoly::RECT_HEIGHT_DIVISOR),
              g.width(), g.height() / DropOverlayPoly::RECT_HEIGHT_DIVISOR),
        TreePosition::RelativeNode{{SplitDirection::Below}, this});
}

NodeDescriptorPoly SplitContainer::SplitNode::buildDescriptor() const
{
    return SplitNodeDescriptorPoly(this->split_->buildDescriptor());
}

void SplitContainer::SplitNode::initializeFromDescriptor(
    const NodeDescriptorPoly &descriptor, SplitContainer *const splitOwner)
{
    if (std::holds_alternative<SplitNodeDescriptorPoly>(descriptor))
    {
        const auto &splitNodeDescriptor =
            std::get<SplitNodeDescriptorPoly>(descriptor);

        auto *const split = new Split(splitOwner);
        split->setChannel(splitNodeDescriptor.decodeChannel());
        split->setModerationMode(splitNodeDescriptor.moderationMode_);
        split->setFilters(splitNodeDescriptor.filters_);
        split->setCheckSpellingOverride(splitNodeDescriptor.spellCheckOverride);

        this->split_ = split;
        splitOwner->addSplit(split);
    }
}

//
// Node
//

SplitContainer::Node::Node()
    : type_(SplitContainer::Node::Type::EmptyRoot)
    , split_(nullptr)
    , parent_(nullptr)
{
}

SplitContainer::Node::Node(Split *_split, Node *_parent)
    : type_(Type::Split)
    , split_(_split)
    , parent_(_parent)
{
}

SplitContainer::Node::Type SplitContainer::Node::getType() const
{
    return this->type_;
}
Split *SplitContainer::Node::getSplit() const
{
    return this->split_;
}

SplitContainer::Node *SplitContainer::Node::getParent() const
{
    return this->parent_;
}

qreal SplitContainer::Node::getHorizontalFlex() const
{
    return this->flexH_;
}

qreal SplitContainer::Node::getVerticalFlex() const
{
    return this->flexV_;
}

const std::vector<std::shared_ptr<SplitContainer::Node>> &
    SplitContainer::Node::getChildren()
{
    return this->children_;
}

bool SplitContainer::Node::isOrContainsNode(SplitContainer::Node *_node)
{
    if (this == _node)
    {
        return true;
    }

    return std::any_of(this->children_.begin(), this->children_.end(),
                       [_node](const auto &n) {
                           return n->isOrContainsNode(_node);
                       });
}

SplitContainer::Node *SplitContainer::Node::findNodeContainingSplit(
    Split *_split)
{
    if (this->type_ == Type::Split && this->split_ == _split)
    {
        return this;
    }

    for (const auto &node : this->children_)
    {
        Node *a = node->findNodeContainingSplit(_split);

        if (a != nullptr)
        {
            return a;
        }
    }
    return nullptr;
}

void SplitContainer::Node::insertSplitRelative(Split *_split,
                                               SplitDirection _direction)
{
    if (this->parent_ == nullptr)
    {
        switch (this->type_)
        {
            case Node::Type::EmptyRoot: {
                this->setSplit(_split);
            }
            break;
            case Node::Type::Split: {
                this->nestSplitIntoCollection(_split, _direction);
            }
            break;
            case Node::Type::HorizontalContainer: {
                this->nestSplitIntoCollection(_split, _direction);
            }
            break;
            case Node::Type::VerticalContainer: {
                this->nestSplitIntoCollection(_split, _direction);
            }
            break;
        }
        return;
    }

    // parent != nullptr
    if (this->parent_->type_ == toContainerType(_direction))
    {
        // hell yeah we'll just insert it next to outselves
        this->insertNextToThis(_split, _direction);
    }
    else
    {
        this->nestSplitIntoCollection(_split, _direction);
    }
}

void SplitContainer::Node::nestSplitIntoCollection(Split *_split,
                                                   SplitDirection _direction)
{
    if (toContainerType(_direction) == this->type_)
    {
        this->children_.emplace_back(std::make_shared<Node>(_split, this));
    }
    else
    {
        // we'll need to nest outselves
        // move all our data into a new node
        auto clone = std::make_shared<Node>();
        clone->type_ = this->type_;
        clone->children_ = std::move(this->children_);
        for (const auto &node : clone->children_)
        {
            node->parent_ = clone.get();
        }
        clone->split_ = this->split_;
        clone->parent_ = this;

        // add the node to our children and change our type
        this->children_.emplace_back(clone);
        this->type_ = toContainerType(_direction);
        this->split_ = nullptr;

        clone->insertNextToThis(_split, _direction);
    }
}

void SplitContainer::Node::insertNextToThis(Split *_split,
                                            SplitDirection _direction)
{
    auto &siblings = this->parent_->children_;

    qreal width = this->parent_->geometry_.width() /
                  std::max<qreal>(0.0001, siblings.size());
    qreal height = this->parent_->geometry_.height() /
                   std::max<qreal>(0.0001, siblings.size());

    if (siblings.size() == 1)
    {
        this->geometry_ = QRect(0, 0, int(width), int(height));
    }

    auto it =
        std::find_if(siblings.begin(), siblings.end(), [this](auto &node) {
            return this == node.get();
        });

    assert(it != siblings.end());
    if (_direction == SplitDirection::Right ||
        _direction == SplitDirection::Below)
    {
        it++;
    }

    auto node = std::make_shared<Node>(_split, this->parent_);
    node->geometry_ = QRectF(0, 0, width, height);
    siblings.insert(it, node);
}

void SplitContainer::Node::setSplit(Split *_split)
{
    assert(this->split_ == nullptr);
    assert(this->children_.empty());

    this->split_ = _split;
    this->type_ = Type::Split;
}

SplitContainer::Position SplitContainer::Node::releaseSplit()
{
    assert(this->type_ == Type::Split);

    if (this->parent_ == nullptr || this->parent_->children_.empty())
    {
        this->type_ = Type::EmptyRoot;
        this->split_ = nullptr;

        Position pos;
        pos.relativeNode_ = nullptr;
        pos.direction_ = SplitDirection::Right;
        return pos;
    }

    auto &siblings = this->parent_->children_;

    auto it = std::find_if(begin(siblings), end(siblings), [this](auto &node) {
        return this == node.get();
    });
    assert(it != siblings.end());

    Position position;
    if (siblings.size() == 2)
    {
        // delete this and move split to parent
        position.relativeNode_ = this->parent_;
        if (this->parent_->type_ == Type::VerticalContainer)
        {
            position.direction_ = siblings.begin() == it
                                      ? SplitDirection::Above
                                      : SplitDirection::Below;
        }
        else
        {
            position.direction_ = siblings.begin() == it
                                      ? SplitDirection::Left
                                      : SplitDirection::Right;
        }

        auto *parent = this->parent_;
        siblings.erase(it);
        const auto &sibling = siblings.front();
        parent->type_ = sibling->type_;
        parent->split_ = sibling->split_;
        std::vector<std::shared_ptr<Node>> nodes =
            std::move(sibling->children_);
        for (auto &node : nodes)
        {
            node->parent_ = parent;
        }
        parent->children_ = std::move(nodes);
    }
    else
    {
        if (this == siblings.back().get())
        {
            position.direction_ =
                this->parent_->type_ == Type::VerticalContainer
                    ? SplitDirection::Below
                    : SplitDirection::Right;
            siblings.erase(it);
            if (!siblings.empty())
            {
                position.relativeNode_ = siblings.back().get();
            }
        }
        else
        {
            position.relativeNode_ = (it + 1)->get();
            position.direction_ =
                this->parent_->type_ == Type::VerticalContainer
                    ? SplitDirection::Above
                    : SplitDirection::Left;
            siblings.erase(it);
        }
    }

    return position;
}

qreal SplitContainer::Node::getFlex(bool isVertical)
{
    return isVertical ? this->flexV_ : this->flexH_;
}

qreal SplitContainer::Node::getSize(bool isVertical)
{
    return isVertical ? this->geometry_.height() : this->geometry_.width();
}

qreal SplitContainer::Node::getChildrensTotalFlex(bool isVertical)
{
    return std::accumulate(this->children_.begin(), this->children_.end(),
                           qreal(0), [=](qreal val, const auto &node) {
                               return val + node->getFlex(isVertical);
                           });
}

void SplitContainer::Node::layout(bool addSpacing, float _scale,
                                  std::vector<DropRect> &dropRects,
                                  std::vector<ResizeRect> &resizeRects)
{
    for (const auto &node : this->children_)
    {
        node->clamp();
    }

    switch (this->type_)
    {
        case Node::Type::Split: {
            QRect rect = this->geometry_.toRect();
            this->split_->setGeometry(
                rect.marginsRemoved(QMargins(1, 1, 0, 0)));
        }
        break;
        case Node::Type::VerticalContainer:
        case Node::Type::HorizontalContainer: {
            bool isVertical = this->type_ == Node::Type::VerticalContainer;

            // vars
            qreal minSize(48 * _scale);

            qreal totalFlex = std::max<qreal>(
                0.0001, this->getChildrensTotalFlex(isVertical));
            qreal totalSize = std::accumulate(
                this->children_.begin(), this->children_.end(), qreal(0),
                [=, this](int val, const auto &node) {
                    return val + std::max<qreal>(
                                     this->getSize(isVertical) /
                                         std::max<qreal>(0.0001, totalFlex) *
                                         node->getFlex(isVertical),
                                     minSize);
                });

            totalSize = std::max<qreal>(0.0001, totalSize);

            qreal sizeMultiplier = this->getSize(isVertical) / totalSize;
            QRectF childRect = this->geometry_;

            // add spacing if reqested
            if (addSpacing)
            {
                qreal offset = std::min<qreal>(this->getSize(!isVertical) * 0.1,
                                               qreal(_scale * 24));

                // droprect left / above
                dropRects.emplace_back(
                    QRectF(this->geometry_.left(), this->geometry_.top(),
                           isVertical ? offset : this->geometry_.width(),
                           isVertical ? this->geometry_.height() : offset)
                        .toRect(),
                    Position(this, isVertical ? SplitDirection::Left
                                              : SplitDirection::Above));

                // droprect right / below
                if (isVertical)
                {
                    dropRects.emplace_back(
                        QRectF(this->geometry_.right() - offset,
                               this->geometry_.top(), offset,
                               this->geometry_.height())
                            .toRect(),
                        Position(this, SplitDirection::Right));
                }
                else
                {
                    dropRects.emplace_back(
                        QRectF(this->geometry_.left(),
                               this->geometry_.bottom() - offset,
                               this->geometry_.width(), offset)
                            .toRect(),
                        Position(this, SplitDirection::Below));
                }

                // shrink childRect
                if (isVertical)
                {
                    childRect.setLeft(childRect.left() + offset);
                    childRect.setRight(childRect.right() - offset);
                }
                else
                {
                    childRect.setTop(childRect.top() + offset);
                    childRect.setBottom(childRect.bottom() - offset);
                }
            }

            // iterate children
            auto pos = int(isVertical ? childRect.top() : childRect.left());
            for (const auto &child : this->children_)
            {
                // set rect
                QRect rect = childRect.toRect();
                if (isVertical)
                {
                    rect.setTop(pos);
                    rect.setHeight(
                        std::max<qreal>(this->geometry_.height() / totalFlex *
                                            child->flexV_,
                                        minSize) *
                        sizeMultiplier);
                }
                else
                {
                    rect.setLeft(pos);
                    rect.setWidth(std::max<qreal>(this->geometry_.width() /
                                                      totalFlex * child->flexH_,
                                                  minSize) *
                                  sizeMultiplier);
                }

                if (child == this->children_.back())
                {
                    rect.setRight(childRect.right() - 1);
                    rect.setBottom(childRect.bottom() - 1);
                }

                child->geometry_ = rect;
                child->layout(addSpacing, _scale, dropRects, resizeRects);

                pos += child->getSize(isVertical);

                // add resize rect
                if (child != this->children_.front())
                {
                    QRectF r = isVertical ? QRectF(this->geometry_.left(),
                                                   child->geometry_.top() - 4,
                                                   this->geometry_.width(), 8)
                                          : QRectF(child->geometry_.left() - 4,
                                                   this->geometry_.top(), 8,
                                                   this->geometry_.height());
                    resizeRects.push_back(
                        ResizeRect(r.toRect(), child.get(), isVertical));
                }

                // normalize flex
                if (isVertical)
                {
                    child->flexV_ =
                        child->flexV_ / totalFlex * this->children_.size();
                    child->flexH_ = 1;
                }
                else
                {
                    child->flexH_ =
                        child->flexH_ / totalFlex * this->children_.size();
                    child->flexV_ = 1;
                }
            }
        }
        break;
        case Node::Type::EmptyRoot:
            break;
    }
}

void SplitContainer::Node::clamp()
{
    this->flexH_ = std::max(0.0, this->flexH_);
    this->flexV_ = std::max(0.0, this->flexV_);
}

SplitContainer::Node::Type SplitContainer::Node::toContainerType(
    SplitDirection _dir)
{
    return _dir == SplitDirection::Left || _dir == SplitDirection::Right
               ? Type::HorizontalContainer
               : Type::VerticalContainer;
}

}  // namespace chatterino

// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/splits/SplitContainer.hpp"

namespace chatterino {

struct SplitContainer::NodeBase
    : public std::enable_shared_from_this<NodeBase> {
protected:
    NodeBase();
    NodeBase(ContainerNode *parent);

public:
    virtual ~NodeBase() = default;

    ContainerNode *parent() const;

    virtual bool isContainer() const = 0;
    virtual bool isOrContainsNode(const NodeBase *node) const;

    virtual NodeBase *findNodeContainingSplit(const Split *split) = 0;

    virtual void fetchGuiRects(QList<QRect> &rects) const = 0;
    virtual void focusSplit() const = 0;
    virtual void layout(const QRect &allottedArea, float scale, bool addSpacing,
                        std::vector<DropRectPoly> &containerDropRects,
                        std::vector<DropRectPoly> &splitDropRects,
                        std::vector<ResizeHandleKit> &resizeKits) = 0;

    virtual NodeDescriptorPoly buildDescriptor() const = 0;
    virtual void initializeFromDescriptor(const NodeDescriptorPoly &descriptor,
                                          SplitContainer *splitOwner) = 0;

protected:
    virtual qreal size(bool isVertical) const = 0;

private:
    QRect geometry_;
    ContainerNode *parent_{};

    friend class SplitContainer;
};

struct SplitContainer::ContainerNode final : public NodeBase {
    ContainerNode();
    ContainerNode(ContainerNode *parent);
    ContainerNode(ContainerNode &&other) noexcept;

    const std::vector<std::shared_ptr<NodeBase>> &children() const;
    const std::vector<qreal> &flexWeights() const;

    bool isContainer() const final;
    bool isOrContainsNode(const NodeBase *node) const final;
    bool isParallel(SplitDirection direction) const;
    bool isVertical() const;

    NodeBase *findNodeContainingSplit(const Split *split) final;

    void appendSplit(Split *split, SplitDirection direction);
    void insertSplit(Split *split, SplitDirection direction,
                     const NodeBase *relNode);
    TreePosition::RelativeNode releaseSplit(Split *split);

    void fetchGuiRects(QList<QRect> &rects) const final;
    void focusSplit() const final;
    void layout(const QRect &allottedArea, float scale, bool addSpacing,
                std::vector<DropRectPoly> &containerDropRects,
                std::vector<DropRectPoly> &splitDropRects,
                std::vector<ResizeHandleKit> &resizeKits) final;
    void resetFlexWeights();

    NodeDescriptorPoly buildDescriptor() const final;
    void initializeFromDescriptor(const NodeDescriptorPoly &descriptor,
                                  SplitContainer *splitOwner) final;

protected:
    qreal size(bool isVertical) const final;

private:
    static constexpr qreal DEFAULT_FLEX = 1.0;

    NodeBase *preferredFocusTarget_{};
    WidgetAxis axis_{WidgetAxis::Horizontal};

    // Parallel vectors
    std::vector<std::shared_ptr<NodeBase>> children_;
    std::vector<qreal> flexWeights_;

    qreal getChildrensTotalFlex() const;

    void insertSplit(Split *split, SplitDirection direction,
                     unsigned int index);
    void flattenChild(ContainerNode *subcontainer);

    // Clamps the flex values ensuring they're never below 0
    void clamp();
    void setAxis(SplitDirection direction);
    void setPreferredTargetRecursive(NodeBase *node);

    friend class SplitContainer;

public:
    std::optional<const ContainerNodeResizeView> createResizeView(
        size_t nodeIndex);
};

struct SplitContainer::SplitNode final : public NodeBase {
    SplitNode(ContainerNode *parent, Split *split = nullptr);

    Split *split() const;

    bool isContainer() const final;

    NodeBase *findNodeContainingSplit(const Split *split) final;

    void fetchGuiRects(QList<QRect> &rects) const final;
    void focusSplit() const final;
    void layout(const QRect &allottedArea, float scale, bool addSpacing,
                std::vector<DropRectPoly> &containerDropRects,
                std::vector<DropRectPoly> &splitDropRects,
                std::vector<ResizeHandleKit> &resizeKits) final;

    NodeDescriptorPoly buildDescriptor() const final;
    void initializeFromDescriptor(const NodeDescriptorPoly &descriptor,
                                  SplitContainer *splitOwner) final;

protected:
    qreal size(bool isVertical) const final;

private:
    Split *split_{};

    friend class SplitContainer;
};

}  // namespace chatterino

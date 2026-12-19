// SPDX-FileCopyrightText: 2016 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/splits/SplitContainer.hpp"

#include "Application.hpp"
#include "common/Common.hpp"
#include "common/QLogging.hpp"
#include "common/WindowDescriptors.hpp"
#include "debug/AssertInGuiThread.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"
#include "util/QMagicEnum.hpp"
#include "widgets/helper/ChannelView.hpp"
#include "widgets/helper/NotebookTab.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/ClosedSplits.hpp"
#include "widgets/splits/DraggedSplit.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainerNodes.hpp"
#include "widgets/Window.hpp"

#include <QApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace chatterino {

bool SplitContainer::isVertical(const WidgetAxis axis)
{
    return axis == WidgetAxis::Vertical;
}

SplitContainer::SplitContainer(Notebook *parent)
    : BaseWidget(parent)
    , overlay_(this)
    , mouseOverPoint_(-10000, -10000)
    , baseNode_(std::make_shared<ContainerNode>())
    , tab_(nullptr)
{
    this->refreshTabTitle();

    this->signalHolder_.managedConnect(
        Split::modifierStatusChanged, [this](Qt::KeyboardModifiers modifiers) {
            if (this->modifierStatus_ != modifiers)
            {
                /* Unset previously handled modifier */
                if (this->modifierStatus_ == SHOW_RESIZE_HANDLES_MODIFIERS)
                {
                    /* Unset resize handle modifier */
                    for (const auto &handle : this->resizeHandles_)
                    {
                        handle->hide();
                        handle->setMouseDown(false);
                    }
                }
                else if (this->modifierStatus_ == SHOW_SPLIT_OVERLAY_MODIFIERS)
                {
                    /* Unset split overlay modifier */
                    this->layout();
                    this->unsetCursor();
                }

                /* Set new modifier */
                if (modifiers == SHOW_RESIZE_HANDLES_MODIFIERS)
                {
                    for (const auto &handle : this->resizeHandles_)
                    {
                        handle->show();
                        handle->raise();
                    }
                }
                else if (modifiers == SHOW_ADD_SPLIT_REGIONS)
                {
                    this->layout();
                    this->setCursor(Qt::PointingHandCursor);
                }

                this->modifierStatus_ = modifiers;
            }
        });

    this->setCursor(Qt::PointingHandCursor);
    this->setAcceptDrops(true);

    this->signalHolder_.managedConnect(this->overlay_.dragEnded, [this]() {
        this->isDragging_ = false;
        this->layout();
    });

    this->overlay_.hide();

    this->setMouseTracking(true);
    this->setAcceptDrops(true);
}

NotebookTab *SplitContainer::getTab() const
{
    return this->tab_;
}

void SplitContainer::setTab(NotebookTab *tab)
{
    this->tab_ = tab;

    this->tab_->page = this;

    this->refreshTab();
}

void SplitContainer::hideResizeHandles()
{
    /* Hide overlays when window is deactivated: appending new split, opening search, focusing a different program, etc */
    this->overlay_.hide();

    for (const auto &handle : this->resizeHandles_) {
        handle->hide();
    }
}

void SplitContainer::resetMouseStatus()
{
    this->mouseOverPoint_ = QPoint(-10000, -10000);
    this->update();
}

Split *SplitContainer::appendNewSplit(const bool openChannelNameDialog)
{
    assertInGuiThread();

    auto *const split = new Split(this);

    this->insertSplit(split);

    if (openChannelNameDialog)
    {
        split->showChangeChannelPopup("Open channel", true, [=, this](bool ok) {
            if (!ok)
            {
                this->deleteSplit(split);
            }
        });
    }

    return split;
}

void SplitContainer::insertSplit(Split *const split, const InsertPosition pos)
{
    if (split == nullptr) {
        return;
    }

    NodeBase *relativeNode = nullptr;
    std::optional<SplitDirection> directionOpt = std::nullopt;
    std::visit(
        [&relativeNode, &directionOpt, rootNode = this->baseNode_]
        (const auto &arg) {
            using T = std::decay_t<decltype(arg)>;
            if constexpr (std::is_same_v<T, TreePosition::Root>) {
                // Do nothing
            }
            else if constexpr (std::is_same_v<T, TreePosition::RelativeNode>) {
                if (arg.node_ && arg.node_->parent_) {
                    assert(rootNode->isOrContainsNode(arg.node_));
                    relativeNode = arg.node_;
                }
            }
            else if constexpr (std::is_same_v<T, TreePosition::RelativeSplit>) {
                if (arg.split_) {
                    relativeNode = rootNode->findNodeContainingSplit(arg.split_);
                }
            }

            directionOpt = arg.direction;
        },
        pos);

    const auto direction = directionOpt.value_or(DEFAULT_SPLIT_DIRECTION);

    /* Insert at root-level */
    if (relativeNode == nullptr || relativeNode->parent_ == nullptr) {
        this->baseNode_->appendSplit(split, direction);
    }
    // The relative node is contained in a sub-container of root
    else {
        ContainerNode *const container = relativeNode->parent_;
        container->insertSplit(split, direction, relativeNode);
    }

    this->addSplit(split);
}

Split *SplitContainer::getSelectedSplit() const
{
    // Safety check
    if (std::ranges::find(this->splits_, this->selected_) == this->splits_.end())
    {
        return nullptr;
    }

    return this->selected_;
}

void SplitContainer::addSplit(Split *const split)
{
    assertInGuiThread();

    split->setParent(this);
    split->show();
    split->setFocus(Qt::FocusReason::MouseFocusReason);
    this->unsetCursor();
    this->splits_.push_back(split);

    this->refreshTab();

    auto &&conns = this->connectionsPerSplit_[split];

    conns.managedConnect(split->getChannelView().tabHighlightRequested,
                         [this, split](HighlightState state) {
                             if (this->tab_ != nullptr)
                             {
                                 this->tab_->updateHighlightState(
                                     state, split->getChannelView());
                             }
                         });

    conns.managedConnect(split->channelChanged, [this, split] {
        if (this->tab_ != nullptr)
        {
            this->tab_->newHighlightSourceAdded(split->getChannelView());
        }
    });

    conns.managedConnect(split->getChannelView().liveStatusChanged, [this]() {
        this->refreshTabLiveStatus();
    });

    conns.managedConnect(split->focused, [this, split] {
        this->setSelected(split);
    });

    conns.managedConnect(split->openSplitRequested, [this](auto channel) {
        this->appendNewSplit(false)->setChannel(channel);
    });

    conns.managedConnect(
        split->actionRequested, [this, split](Split::Action action) {
            switch (action)
            {
                case Split::Action::RefreshTab:
                    this->refreshTab();
                    break;

                case Split::Action::ResetMouseStatus:
                    this->resetMouseStatus();
                    break;

                case Split::Action::AppendNewSplit:
                    this->appendNewSplit(true);
                    break;

                case Split::Action::Delete: {
                    this->deleteSplit(split);
                    auto *tab = this->getTab();
                    QObject::connect(tab, &QWidget::destroyed, [tab]() mutable {
                        ClosedSplits::invalidateTab(tab);
                    });
                    ClosedSplits::push({split->getChannel()->getName(),
                                        split->getFilters(), tab});
                }
                break;

                case Split::Action::SelectSplitLeft:
                    this->selectNextSplit(SplitDirection::Left);
                    break;
                case Split::Action::SelectSplitRight:
                    this->selectNextSplit(SplitDirection::Right);
                    break;
                case Split::Action::SelectSplitAbove:
                    this->selectNextSplit(SplitDirection::Above);
                    break;
                case Split::Action::SelectSplitBelow:
                    this->selectNextSplit(SplitDirection::Below);
                    break;
            }
        });

    // Intra-split splitting
    conns.managedConnect(
        split->insertSplitRequested, [this](const SplitDirection dir, Split *const source) {
            auto *const s = new Split(this);
            this->insertSplit(s, TreePosition::RelativeSplit{{dir}, source});
        });

    this->layout();
}

void SplitContainer::setSelected(Split *const split)
{
    // Safety check
    if (std::ranges::find(this->splits_, split) == this->splits_.end())
    {
        return;
    }

    this->selected_ = split;

    if (NodeBase *const node = this->baseNode_->findNodeContainingSplit(split))
    {
        node->focusSplit();    // NOTE: this is redundant when selecting split with arrow keys, but not sure if it can be avoided
        node->parent_->setPreferredTargetRecursive(node);
    }
}

SplitContainer::TreePosition::RelativeNode SplitContainer::releaseSplit(Split *const split)
{
    assertInGuiThread();

    const NodeBase *const node = this->baseNode_->findNodeContainingSplit(split);
    assert(node != nullptr);

    if (const auto iter = std::ranges::find(this->splits_, split);
        iter != this->splits_.end())
    {
        this->splits_.erase(std::ranges::find(this->splits_, split));
    }
    split->setParent(nullptr); // TODO: Should this be moved to deleteSplit before deleteLater() is called?

    const TreePosition::RelativeNode position = this->baseNode_->releaseSplit(split);
    this->layout();

    if (this->splits_.empty())
    {
        this->setSelected(nullptr);
        this->setCursor(Qt::PointingHandCursor);
    }
    else
    {
        this->splits_.front()->setFocus(Qt::FocusReason::MouseFocusReason);
    }

    this->refreshTab();

    if (const auto iter = this->connectionsPerSplit_.find(split);
        iter != this->connectionsPerSplit_.end())
    {
        this->connectionsPerSplit_.erase(iter);
    }

    return position;
}

void SplitContainer::deleteSplit(Split *const split)
{
    // Queue up save because: Split removed
    getApp()->getWindows()->queueSave();

    assertInGuiThread();
    assert(split != nullptr);

    split->deleteLater();

    this->releaseSplit(split);
}

void SplitContainer::selectNextSplit(const SplitDirection direction)
{
    assertInGuiThread();

    if (const NodeBase *const node = this->baseNode_->findNodeContainingSplit(this->selected_)) {
        this->selectSplitRecursive(node, direction);
    }
}

void SplitContainer::selectSplitRecursive(const NodeBase *const node, const SplitDirection direction)
{
    const auto *const container = node->parent();
    if (container == nullptr) {
        return;
    }

    if (container->isParallel(direction))
    {
        const auto &children = container->children_;

        const auto nodeIter = std::ranges::find_if(
            children,
            // NOTE: overkill but want to test constifying everything; copy makes const pointer
            [n = static_cast<const NodeBase*>(node)]
            (const auto &other) {
                return n == other.get();
            });
        assert(nodeIter != children.end());

        if (direction == SplitDirection::Left ||
            direction == SplitDirection::Above)
        {
            if (nodeIter == children.begin())
            {
                this->selectSplitRecursive(container, direction);
            }
            else
            {
                /* Focus on node's head-bound neighbor */
                (*std::prev(nodeIter))->focusSplit();
            }
        }
        else
        {
            if (nodeIter == std::prev(children.end()))
            {
                this->selectSplitRecursive(container, direction);
            }
            else
            {
                /* Focus on node's tail-bound neighbor */
                (*std::next(nodeIter))->focusSplit();
            }
        }
    }
    else
    {
        this->selectSplitRecursive(container, direction);
    }
}

Split *SplitContainer::getTopRightSplit(const ContainerNode *const container)
{
    assert(container != nullptr);
    if (container->children_.empty()) {
        return nullptr;
    }

    const NodeBase *const topRightNode = container->isVertical()
                                 ? container->children_.front().get()
                                 : container->children_.back().get();
    if (topRightNode->isContainer()) {
        return this->getTopRightSplit(dynamic_cast<const ContainerNode *>(topRightNode));
    }

    const auto *const topRightSplitNode = dynamic_cast<const SplitNode *>(topRightNode);
    assert(topRightSplitNode != nullptr);
    return topRightSplitNode->split_;
}

void SplitContainer::layout()
{
    /* Update top-right split */
    // Handle this first in case that *this->topRight_ is scheduled for deletion
    auto *const topRight = this->getTopRightSplit(this->baseNode_.get());
    if (this->topRight_)
    {
        this->topRight_->setIsTopRightSplit(false);
    }
    this->topRight_ = topRight;
    if (topRight)
    {
        this->topRight_->setIsTopRightSplit(true);
    }

    if (this->disableLayouting_)
    {
        return;
    }

    if (this->splits_.empty())
    {
        const QRect g = this->rect();
        this->overlay_.setRects({
            {
                QRect(g.left(), g.top(), g.width() - 1, g.height() - 1),
                TreePosition::RelativeNode{{DEFAULT_SPLIT_DIRECTION}, nullptr}
            }
        });

        /* Schedule a paint event */
        this->update();
        return;
    }

    /* Lay out our splits */
    std::vector<DropRect> containerDropRects;
    std::vector<DropRect> splitDropRects;
    splitDropRects.reserve(this->splits_.size());
    std::vector<ResizeHandleKit> resizeKits;

    // Check children size for root node, which is the only valid container that can have less than 2 children
    const bool addSpacing =
        this->baseNode_->children_.size() >= 2 &&
        (Split::modifierStatus == SHOW_ADD_SPLIT_REGIONS || this->isDragging_);

    this->baseNode_->layout(this->rect().adjusted(-1, -1, 0, 0),
                            this->scale(),
                            addSpacing,
                            containerDropRects,
                            splitDropRects,
                            resizeKits);

    /* Set our container appendages */
    this->dropRects_ = containerDropRects;

    /* Set our drop overlay rects */
    containerDropRects.append_range(std::move(splitDropRects));
    this->overlay_.setRects(std::move(containerDropRects));

    /* Create our resize handles between nodes */
    if (!resizeKits.empty()) {
        /* Prepare space to set our new resize handles */
        if (this->resizeHandles_.size() > resizeKits.size()) {
            this->resizeHandles_.resize(resizeKits.size());
        }
        else {
            this->resizeHandles_.reserve(resizeKits.size());
        }

        /* Reassign our current memory to new resize handles */
        // NOTE: Reusing these memory addresses is only guaranteed to work since
        //       resize events and tree modification are separate, and this->resizeHandles_
        //       is expected not to change or desync. But conceptually, this doesn't
        //       seem like a great way to do it. It would be good if layout could
        //       be modularized between a container's node structure modification,
        //       like insertion/deletion, and superficial node modifications,
        //       like resizing. Then we could guarantee that no structural changes
        //       need to be made and only modify some data.
        size_t i = 0;
        unsigned int invalidHandles = 0;
        for (const auto &handle : this->resizeHandles_) {
            const auto kit = resizeKits.at(i);

            if (const auto containerView = kit.container->createResizeView(kit.childIndex)) {
                handle->setContainerView(containerView.value());
            }
            else {
                ++invalidHandles;
                continue;
            }
            handle->setGeometry(kit.rect);
            handle->setAxis(kit.axis);

            ++i;
        }
        /* Create new handles */
        for (; i < resizeKits.size(); ++i) {
            const auto kit = resizeKits.at(i);
            if (auto containerView = kit.container->createResizeView(kit.childIndex)) {
                this->resizeHandles_.push_back(
                    std::make_unique<ResizeHandle>(
                        this,
                        containerView.value(),
                        kit.rect,
                        kit.axis));
            }
        }

        /* Set our vector to only hold valid handles */
        if (invalidHandles > 0) {
            this->resizeHandles_.resize(this->resizeHandles_.size() - invalidHandles);
        }
    }

    /* Schedule a paint event */
    this->update();
}

void SplitContainer::resizeEvent(QResizeEvent *event)
{
    BaseWidget::resizeEvent(event);

    this->layout();
}

void SplitContainer::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        if (this->splits_.empty())
        {
            // "Add Chat" was clicked
            this->appendNewSplit(true);
            this->mouseOverPoint_ = QPoint(-10000, -10000);

            //            this->setCursor(QCursor(Qt::ArrowCursor));
        }
        // Outer-boundary splitting
        else
        {
            const auto it = std::ranges::find_if(this->dropRects_,
                                                 [event](DropRect &rect) {
                                                     return rect.rect.contains(event->pos());
                                                 });
            if (it != this->dropRects_.end())
            {
                auto *const s = new Split(this);
                this->insertSplit(s, it->position);
            }
        }
    }
}

void SplitContainer::paintSplitCreationMenu(QPainter *const painter) const
{
    painter->fillRect(this->rect(), this->theme->splits.background);

    painter->setPen(this->theme->splits.header.text);
    painter->setFont(getApp()->getFonts()->getFont(FontStyle::ChatMedium, this->scale()));

    QString text = "Click to add a split";
    if (const auto *const notebook = dynamic_cast<const Notebook *>(this->parentWidget()))
    {
        if (notebook->getPageCount() > 1)
        {
            text += "\n\nAfter adding hold <Ctrl+Alt> to move or split it.";
        }
    }

    painter->drawText(this->rect(), text, QTextOption(Qt::AlignCenter));

    const auto accentColor = (QApplication::activeWindow() == this->window()
                                  ? this->theme->tabs.selected.backgrounds.regular
                                  : this->theme->tabs.selected.backgrounds.unfocused);

    painter->fillRect(0, 0, this->width(), 1, accentColor);
}

void SplitContainer::paintSplitBorders(QPainter *const painter) const
{
    QList<QRect> rects;
    rects.reserve(this->splits_.size());
    this->baseNode_->fetchGuiRects(rects);

    painter->setPen(this->theme->tabs.dividerLine);
    painter->drawRects(rects);
}

void SplitContainer::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);

    if (this->splits_.empty())
    {
        this->paintSplitCreationMenu(&painter);
        return;
    }

    this->paintSplitBorders(&painter);

    /* Paint our container appendages */
    const QColor background = getApp()->getThemes()->splits.dropTargetRect;
    painter.setBrush(background);

    QColor border = getApp()->getThemes()->splits.dropTargetRectBorder;
    painter.setPen(border);

    std::optional<QRect> highlightedAppendage = std::nullopt;

    QList<QLine> lines;
    lines.reserve(this->dropRects_.size() * 2);
    static constexpr int lineOffset = 12;

    /*
     * Draw our default container-appendage rects. Cache their plus signs, and the highlighted appendage if there is one.
     * Draw our caches after looping to avoid continual pen changes.
     */
    for (const auto &dropRect : this->dropRects_)
    {
        const auto fittedRect = dropRect.rect.marginsRemoved(QMargins(2, 2, 2, 2));

        if (!highlightedAppendage.has_value() && dropRect.rect.contains(this->mouseOverPoint_))
        {
            highlightedAppendage = fittedRect;
        }
        else {
            painter.drawRect(fittedRect);
        }

        /* Create the plus signs centered in the appendages */
        const int maxLineLength = std::min<int>(dropRect.rect.width(), dropRect.rect.height()) - lineOffset;
        if (maxLineLength > 0) {
            const int segmentLength = maxLineLength / 2;

            const int centerHeight = (fittedRect.height() / 2);
            const int centerWidth = (fittedRect.width() / 2);

            // Horizontal line
            lines.emplace_back((fittedRect.left() + centerWidth - segmentLength),
                               (fittedRect.top() + centerHeight),
                               (fittedRect.left() + centerWidth + segmentLength),
                               (fittedRect.top() + centerHeight));

            // Vertical line
            lines.emplace_back((fittedRect.left() + centerWidth),
                               (fittedRect.top() + centerHeight - segmentLength),
                               (fittedRect.left() + centerWidth),
                               (fittedRect.top() + centerHeight + segmentLength));
        }
    }

    if (highlightedAppendage.has_value()) {
        border.setAlpha(255);
        painter.setPen(border);
        painter.drawRect(highlightedAppendage.value());
    }

    if (this->theme->isLightTheme())
    {
        painter.setPen(QColor(0, 0, 0));
    }
    else
    {
        painter.setPen(QColor(255, 255, 255));
    }
    painter.drawLines(lines);

    const auto accentColor = (QApplication::activeWindow() == this->window()
                                  ? this->theme->tabs.selected.backgrounds.regular
                                  : this->theme->tabs.selected.backgrounds.unfocused);

    painter.fillRect(0, 0, this->width(), 1, accentColor);
}

void SplitContainer::dragEnterEvent(QDragEnterEvent *event)
{
    if (!event->mimeData()->hasFormat("chatterino/split"))
    {
        return;
    }

    if (!isDraggingSplit())
    {
        return;
    }

    this->isDragging_ = true;

    this->layout();

    this->overlay_.setGeometry(this->rect());
    this->overlay_.show();
    this->overlay_.raise();
}

void SplitContainer::mouseMoveEvent(QMouseEvent *event)
{
    if (Split::modifierStatus == SHOW_SPLIT_OVERLAY_MODIFIERS)
    {
        this->setCursor(Qt::PointingHandCursor);
    }

    this->mouseOverPoint_ = event->pos();
    this->update();
}

void SplitContainer::leaveEvent(QEvent * /*event*/)
{
    this->mouseOverPoint_ = QPoint(-10000, -10000);
    this->update();
}

void SplitContainer::focusInEvent(QFocusEvent * /*event*/)
{
    // NOTE: this seems to only fire on first selection of a new tab?
    //       but empty tabs repeatedly fire???
    if (this->baseNode_->findNodeContainingSplit(this->selected_) != nullptr)
    {
        this->selected_->setFocus();
        return;
    }

    if (!this->splits_.empty())
    {
        this->splits_.front()->setFocus();
    }
}

void SplitContainer::refreshTab()
{
    this->refreshTabTitle();
    this->refreshTabLiveStatus();
}

std::vector<Split *> SplitContainer::getSplits() const
{
    return this->splits_;
}

SplitContainer::ContainerNode *SplitContainer::getBaseNode()
{
    return this->baseNode_.get();
}

NodeDescriptor SplitContainer::buildDescriptor() const
{
    return this->baseNode_->buildDescriptor();
}

void SplitContainer::applyFromDescriptor(const NodeDescriptor &rootNodeDescriptor)
{
    assert(this->baseNode_->children_.empty());
    assert(this->baseNode_->flexWeights_.empty());

    this->disableLayouting_ = true;
    this->baseNode_->initializeFromDescriptor(rootNodeDescriptor, this);
    this->disableLayouting_ = false;

    this->layout();
}

void SplitContainer::popup()
{
    Window &window =
        getApp()->getWindows()->createWindow(WindowType::Popup, {});
    auto *const popupContainer = window.getNotebook().getOrAddSelectedPage();

    QJsonObject encodedTab;
    WindowManager::encodeTab(this, true, encodedTab);

    const TabDescriptor tab = TabDescriptor::loadFromJSON(encodedTab);

    // custom title
    if (!tab.customTitle_.isEmpty())
    {
        popupContainer->getTab()->setCustomTitle(tab.customTitle_);
    }

    // highlighting on new messages
    popupContainer->getTab()->setHighlightsEnabled(tab.highlightsEnabled_);

    // splits
    if (tab.rootNode_)
    {
        popupContainer->applyFromDescriptor(*tab.rootNode_);
    }

    window.show();
}

void SplitContainer::refreshTabTitle()
{
    if (this->tab_ == nullptr)
    {
        return;
    }

    QString newTitle = "";
    bool first = true;

    for (const auto &chatWidget : this->splits_)
    {
        const auto channelName = chatWidget->getChannel()->getLocalizedName();
        if (channelName.isEmpty())
        {
            continue;
        }

        if (!first)
        {
            newTitle += ", ";
        }
        newTitle += channelName;

        first = false;
    }

    if (newTitle.isEmpty())
    {
        newTitle = "empty";
    }

    this->tab_->setDefaultTitle(newTitle);
}

void SplitContainer::refreshTabLiveStatus()
{
    if (this->tab_ == nullptr)
    {
        return;
    }

    bool liveStatus = false;
    bool rerunStatus = false;
    for (const auto &s : this->splits_)
    {
        auto c = s->getChannel();
        if (c->isRerun())
        {
            rerunStatus = true;
            continue;  // reruns are also marked as live, SKIP
        }
        if (c->isLive())
        {
            liveStatus = true;
            break;
        }
    }

    if (this->tab_->setLive(liveStatus) || this->tab_->setRerun(rerunStatus))
    {
        auto *const notebook = dynamic_cast<Notebook *>(this->parentWidget());
        if (notebook)
        {
            notebook->refresh();
        }
    }
}

SplitContainer::DropOverlay::DropOverlay(SplitContainer *const parent)
    : QWidget(parent)
    , parent_(parent)
    , mouseOverPoint_(-10000, -10000)
{
    this->setMouseTracking(true);
    this->setAcceptDrops(true);
}

void SplitContainer::DropOverlay::dragEnterEvent(QDragEnterEvent *const event)
{
    event->acceptProposedAction();
}

void SplitContainer::DropOverlay::dragMoveEvent(QDragMoveEvent *const event)
{
    event->acceptProposedAction();

    this->mouseOverPoint_ = event->position().toPoint();
    this->update();
}

void SplitContainer::DropOverlay::dragLeaveEvent(QDragLeaveEvent * /*event*/)
{
    this->mouseOverPoint_ = QPoint(-10000, -10000);
    this->close();
    this->dragEnded.invoke();
}

void SplitContainer::DropOverlay::dropEvent(QDropEvent *const event)
{
    std::optional<TreePosition::RelativeNode> positionOpt = std::nullopt;
    for (const DropRect &rect : this->rects_)
    {
        if (rect.rect.contains(this->mouseOverPoint_))
        {
            positionOpt = rect.position;
            break;
        }
    }

    if (!positionOpt)
    {
        qCDebug(chatterinoWidget) << "No valid drop rectangle under cursor";
        return;
    }

    auto *const draggedSplit = dynamic_cast<Split *>(event->source());
    if (!draggedSplit)
    {
        qCDebug(chatterinoWidget)
        << "Dropped something that wasn't a split onto a split container";
        return;
    }

    this->parent_->insertSplit(draggedSplit, positionOpt.value());
    this->parent_->setSelected(draggedSplit);
    event->acceptProposedAction();

    this->mouseOverPoint_ = QPoint(-10000, -10000);
    this->close();
    this->dragEnded.invoke();
}

void SplitContainer::DropOverlay::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);

    for (const DropRect &rect : this->rects_)
    {
        /* Highlight the hovered-over drop rect */
        if (rect.rect.contains(this->mouseOverPoint_))
        {
            painter.setBrush(getApp()->getThemes()->splits.dropPreview);
            painter.setPen(getApp()->getThemes()->splits.dropPreviewBorder);
            painter.drawRect(rect.rect);
            return;
        }
    }
}

void SplitContainer::DropOverlay::setRects(std::vector<DropRect> &&rects)
{
    this->rects_ = std::move(rects);
}

SplitContainer::ResizeHandle::ResizeHandle(
    SplitContainer *const parent, ContainerNodeResizeView containerView,
    const QRect rect, const WidgetAxis axis)
    : QWidget(parent)
    , containerView_(containerView)
    , parent_(parent)
{
    this->setGeometry(rect);
    this->setAxis(axis);
    this->setMouseTracking(true);
    this->hide();
}

void SplitContainer::ResizeHandle::setAxis(const WidgetAxis axis)
{
    this->axis_ = axis;
    this->setCursor(isVertical(this->axis_) ? Qt::SplitHCursor : Qt::SplitVCursor);
}

void SplitContainer::ResizeHandle::setContainerView(
    const ContainerNodeResizeView &containerView)
{
    this->containerView_ = containerView;
}

void SplitContainer::ResizeHandle::setMouseDown(const bool isMouseDown)
{
    this->isMouseDown_ = isMouseDown;
}

void SplitContainer::ResizeHandle::mouseMoveEvent(QMouseEvent *const event)
{
    if (!this->isMouseDown_)
    {
        return;
    }

    const QRect &area = this->containerView_.area();
    const QPoint topLeft = this->parent_->mapToGlobal(area.topLeft());
    const QPoint bottomRight = this->parent_->mapToGlobal(area.bottomRight());

    /* Confine the mouse movement to within the resize area */
    const auto globalPos = event->globalPosition().toPoint();
    const int globalX = topLeft.x() > globalPos.x()
                            ? topLeft.x()
                            : (bottomRight.x() < globalPos.x() ? bottomRight.x()
                                                               : globalPos.x());
    const int globalY = topLeft.y() > globalPos.y()
                            ? topLeft.y()
                            : (bottomRight.y() < globalPos.y() ? bottomRight.y()
                                                               : globalPos.y());
    const QPoint mousePoint(globalX, globalY);

    /* Resize splits and move this handle */
    qreal &sourceFlex = *this->containerView_.sourceFlexRegister();
    qreal &neighborFlex = *this->containerView_.neighborFlexRegister();
    const qreal totalFlex = sourceFlex + neighborFlex;

    if (isVertical(this->axis_))
    {
        const qreal newNeighborXBorder = (mousePoint.x() - topLeft.x());
        neighborFlex = totalFlex *
                       (newNeighborXBorder / (bottomRight.x() - topLeft.x()));
        sourceFlex = totalFlex - neighborFlex;

    }
    else
    {
        const qreal newNeighborYBorder = (mousePoint.y() - topLeft.y());
        neighborFlex = totalFlex *
                       (newNeighborYBorder / (bottomRight.y() - topLeft.y()));
        sourceFlex = totalFlex - neighborFlex;
    }

    // No need to this->move(). Call layout() to dynamically resize our splits.
    // And the new position will be set in layout().
    this->parent_->layout();
}

void SplitContainer::ResizeHandle::mousePressEvent(QMouseEvent *const event)
{
    this->isMouseDown_ = true;

    if (event->button() == Qt::RightButton)
    {
        this->resetFlex();
    }
}

void SplitContainer::ResizeHandle::mouseReleaseEvent(QMouseEvent * /*event*/)
{
    this->isMouseDown_ = false;
}

void SplitContainer::ResizeHandle::mouseDoubleClickEvent(QMouseEvent *const event)
{
    event->accept();

    this->resetFlex();
}

void SplitContainer::ResizeHandle::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setPen(QPen(getApp()->getThemes()->splits.resizeHandle, 2));

    painter.fillRect(this->rect(),
                     getApp()->getThemes()->splits.resizeHandleBackground);

    /* Draw a highlighted line down the center of this handle */
    if (isVertical(this->axis_))
    {
        const int centerX = this->width() / 2;
        painter.drawLine(centerX, 0, centerX, this->height());
    }
    else
    {
        const int centerY = this->height() / 2;
        painter.drawLine(0, centerY, this->width(), centerY);
    }
}

void SplitContainer::ResizeHandle::resetFlex()
{
    this->containerView_.callResetFlexWeights();
    this->parent_->layout();
}

QRect &SplitContainer::ContainerNodeResizeView::area()
{
    return this->effectiveArea_;
}

qreal *SplitContainer::ContainerNodeResizeView::sourceFlexRegister()
{
    return this->sourceFlexRegister_;
}

qreal *SplitContainer::ContainerNodeResizeView::neighborFlexRegister()
{
    return this->neighborFlexRegister_;
}

SplitContainer::WidgetAxis SplitContainer::ContainerNodeResizeView::axis()
{
    return this->container_->axis_;
}

void SplitContainer::ContainerNodeResizeView::callResetFlexWeights()
{
    this->container_->resetFlexWeights();
}

SplitContainer::ContainerNodeResizeView::ContainerNodeResizeView(
    ContainerNode *const container, const size_t nodeIndex, const QRect &area)
    : effectiveArea_(area)
    , container_(container)
    , sourceFlexRegister_(&container_->flexWeights_.at(nodeIndex))
    , neighborFlexRegister_(&container_->flexWeights_.at(nodeIndex - 1))
{}

SplitContainer::ResizeHandleKit::ResizeHandleKit(const QRect &rect, ContainerNode *const container, const size_t childIndex, const WidgetAxis axis)
    : rect(rect)
    , container(container)
    , childIndex(childIndex)
    , axis(axis)
{}

SplitContainer::DropRect::DropRect(const QRect &rect, const TreePosition::RelativeNode &position)
    : rect(rect)
    , position(position)
{}

}  // namespace chatterino

// SPDX-FileCopyrightText: 2016 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/WindowDescriptors.hpp"
#include "widgets/BaseWidget.hpp"
#include "widgets/splits/SplitCommon.hpp"

#include <pajlada/signals/signal.hpp>
#include <pajlada/signals/signalholder.hpp>
#include <QDragEnterEvent>
#include <QRect>
#include <QWidget>

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

class QJsonObject;

namespace chatterino {

class Split;
class NotebookTab;
class Notebook;

//
// Note: This class is a spaghetti container. There is a lot of spaghetti code
// inside but it doesn't expose any of it publicly.
//

class SplitContainer final : public BaseWidget
{
    Q_OBJECT

private:
    struct NodeBase;
    struct ContainerNodeResizeView;

public:
    struct ContainerNode;
    struct SplitNode;

    enum class WidgetAxis { Horizontal, Vertical };
    static bool isVertical(WidgetAxis axis);

    struct TreePosition {
    private:
        struct DirectionalPositionBase {
            std::optional<SplitDirection> direction{std::nullopt};
        };

    public:
        struct Root final : public DirectionalPositionBase {
        };
        struct RelativeNode final : public DirectionalPositionBase {
            NodeBase *node_{nullptr};
        };
        struct RelativeSplit final : public DirectionalPositionBase {
            Split *split_{nullptr};
        };
    };
    using InsertPosition = std::variant<TreePosition::Root, TreePosition::RelativeNode, TreePosition::RelativeSplit>;

private:
    struct DropRect final {
        QRect rect;
        TreePosition::RelativeNode position;

        DropRect(const QRect &rect, const TreePosition::RelativeNode &position);
    };

    struct ResizeHandleKit final {
        QRect rect;
        ContainerNode *container;
        size_t childIndex;
        WidgetAxis axis;

        ResizeHandleKit(const QRect &rect, ContainerNode *container, size_t childIndex, WidgetAxis axis);
    };

    class DropOverlay final : public QWidget
    {
    public:
        static constexpr unsigned int RECT_HEIGHT_DIVISOR = 2;
        static constexpr unsigned int RECT_WIDTH_DIVISOR = 3;

        pajlada::Signals::NoArgSignal dragEnded;

        DropOverlay(SplitContainer *parent = nullptr);
        void setRects(std::vector<SplitContainer::DropRect> &&rects);

    protected:
        void dragEnterEvent(QDragEnterEvent *event) final;
        void dragMoveEvent(QDragMoveEvent *event) final;
        void dragLeaveEvent(QDragLeaveEvent *event) final;
        void dropEvent(QDropEvent *event) final;
        void paintEvent(QPaintEvent *event) final;

    private:
        SplitContainer *parent_;
        QPoint mouseOverPoint_;
        std::vector<DropRect> rects_;
    };

    struct ContainerNodeResizeView {
        ContainerNodeResizeView() = delete;

        // Interface for container's member variables
        QRect &area();
        qreal *sourceFlexRegister();
        qreal *neighborFlexRegister();
        WidgetAxis axis();

        // Interface for container's member functions
        void callResetFlexWeights();

    private:
        ContainerNodeResizeView(ContainerNode *container, size_t nodeIndex,
                                const QRect &area);

        QRect effectiveArea_;
        ContainerNode *container_{};
        qreal *
            sourceFlexRegister_{};  // Register for node that has a resize handle
        qreal *
            neighborFlexRegister_{};  // Register for source's neighbor that is interlinked

        friend struct ContainerNode;
    };

    class ResizeHandle final : public QWidget
    {
    public:
        static constexpr unsigned int DEFAULT_WIDTH = 8;
        // Used to center the handle along split borders
        static constexpr unsigned int BORDER_OFFSET = DEFAULT_WIDTH / 2;

        ResizeHandle(SplitContainer *parent,
                         ContainerNodeResizeView containerView, QRect rect,
                         WidgetAxis axis);

        void setAxis(WidgetAxis axis);
        void setContainerView(const ContainerNodeResizeView &containerView);
        void setMouseDown(bool isMouseDown);

    protected:
        void mouseMoveEvent(QMouseEvent *event) final;
        void mousePressEvent(QMouseEvent *event) final;
        void mouseReleaseEvent(QMouseEvent *event) final;
        void mouseDoubleClickEvent(QMouseEvent *event) final;
        void paintEvent(QPaintEvent *event) final;

    private:
        void resetFlex();

        ContainerNodeResizeView containerView_;
        SplitContainer *parent_{};
        WidgetAxis axis_{WidgetAxis::Vertical};
        bool isMouseDown_{false};
    };

public:
    SplitContainer(Notebook *parent);

    Split *appendNewSplit(bool openChannelNameDialog);

    // Insert split into the base node of this container
    // Default values for each field must be specified due to these bugs:
    //  - https://bugs.llvm.org/show_bug.cgi?id=36684
    //  - https://gcc.gnu.org/bugzilla/show_bug.cgi?id=96645
    void insertSplit(Split *split,
                     InsertPosition pos = TreePosition::Root{{std::nullopt}});

    // Returns a pointer to the selected split
    Split *getSelectedSplit() const;
    TreePosition::RelativeNode releaseSplit(Split *split);

    void deleteSplit(Split *split);

    void selectNextSplit(SplitDirection direction);
    void setSelected(Split *split);

    std::vector<Split *> getSplits() const;

    void refreshTab();

    NotebookTab *getTab() const;
    ContainerNode *getBaseNode();

    void setTab(NotebookTab *tab);
    void hideResizeHandles();
    void resetMouseStatus();

    NodeDescriptor buildDescriptor() const;
    void applyFromDescriptor(const NodeDescriptor &rootNodeDescriptor);

    void popup();

protected:
    void paintEvent(QPaintEvent *event) override;

    void focusInEvent(QFocusEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

    void dragEnterEvent(QDragEnterEvent *event) override;

    void resizeEvent(QResizeEvent *event) override;

private:
    void layout();

    void selectSplitRecursive(const NodeBase *node, SplitDirection direction);

    void paintSplitBorders(QPainter *painter) const;
    void paintSplitCreationMenu(QPainter *painter) const;

    void addSplit(Split *split);

    Split *getTopRightSplit(const ContainerNode *container);

    void refreshTabTitle();
    void refreshTabLiveStatus();

    static constexpr SplitDirection DEFAULT_SPLIT_DIRECTION = SplitDirection::Right;

    // Used to draw appendage rects that are used by the split overlay and drop overlay
    std::vector<DropRect> dropRects_;

    DropOverlay overlay_;
    std::vector<std::unique_ptr<ResizeHandle>> resizeHandles_;

    QPoint mouseOverPoint_;

    std::shared_ptr<ContainerNode> baseNode_;
    Split *selected_{};
    Split *topRight_{};
    bool disableLayouting_{};

    NotebookTab *tab_;
    std::vector<Split *> splits_;

    std::unordered_map<Split *, pajlada::Signals::SignalHolder>
        connectionsPerSplit_;

    pajlada::Signals::SignalHolder signalHolder_;

    Qt::KeyboardModifiers modifierStatus_ = Qt::NoModifier;

    // Specifies whether the user is currently dragging something over this container
    bool isDragging_ = false;
};

}  // namespace chatterino

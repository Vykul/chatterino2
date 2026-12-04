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

public:
    struct Node;
    struct NodeBase;
    struct NodeContainer;
    struct NodeData;

    struct Position final {
    private:
        Position() = default;
        Position(Node *relativeNode, SplitDirection direction)
            : relativeNode_(relativeNode)
            , direction_(direction)
        {
        }

        Node *relativeNode_{nullptr};
        SplitDirection direction_{SplitDirection::Right};

        friend struct Node;
        friend class SplitContainer;
    };

    struct PositionPoly final {
        // TODO: move to source file
        NodeBase *getRelativeNode() const {
            return this->relativeNode_;
        }

        SplitDirection getDirection() const {
            return this->direction_;
        }

    private:
        PositionPoly() = default;
        PositionPoly(NodeBase *relativeNode, SplitDirection direction)
            : relativeNode_(relativeNode)
            , direction_(direction)
        {
        }

        NodeBase *relativeNode_{nullptr};
        SplitDirection direction_{DEFAULT_SPLIT_DIRECTION};

        friend struct NodeBase;
        friend class SplitContainer;
    };

private:
    struct DropRect final {
        QRect rect;
        Position position;

        DropRect(const QRect &_rect, const Position &_position)
            : rect(_rect)
            , position(_position)
        {
        }
    };
    struct DropRectPoly final {
        QRect rect;
        PositionPoly position;

        DropRectPoly(const QRect &_rect, const PositionPoly &_position)
            : rect(_rect)
            , position(_position)
        {
        }
    };

    struct ResizeRect final {
        QRect rect;
        Node *node;
        bool vertical;

        ResizeRect(const QRect &_rect, Node *_node, bool _vertical)
            : rect(_rect)
            , node(_node)
            , vertical(_vertical)
        {
        }
    };
    struct ResizeRectPoly final {
        QRect rect;
        NodeContainer *container;
        size_t childIndex;
        bool isVertical;

        ResizeRectPoly(const QRect &_rect, NodeContainer *_container, size_t _childIndex, bool _isVertical)
            : rect(_rect)
            , container(_container)
            , childIndex(_childIndex)
            , isVertical(_isVertical)
        {
        }
    };

public:
    struct Node final : public std::enable_shared_from_this<Node> {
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
        Split *getSplit() const;    // Leaf
        Node *getParent() const;    // Base
        qreal getHorizontalFlex() const;    // Leaf?
        qreal getVerticalFlex() const;  // Leaf?
        const std::vector<std::shared_ptr<Node>> &getChildren();    // Container

    private:
        bool isOrContainsNode(Node *_node); // Base Virtual
        Node *findNodeContainingSplit(Split *_split);   // Container
        void insertSplitRelative(Split *_split, SplitDirection _direction); // Container
        void nestSplitIntoCollection(Split *_split, SplitDirection _direction); // Container
        void insertNextToThis(Split *_split, SplitDirection _direction);    // Container
        void setSplit(Split *_split);   // Leaf
        Position releaseSplit();    // Container
        qreal getFlex(bool isVertical); // Leaf?
        qreal getSize(bool isVertical); // Leaf?
        qreal getChildrensTotalFlex(bool isVertical);   // Container
        void layout(bool addSpacing, float _scale,  // Container
                    std::vector<DropRect> &dropRects_,
                    std::vector<ResizeRect> &resizeRects);

        // Clamps the flex values ensuring they're never below 0
        void clamp();   // Leaf?

        static Type toContainerType(SplitDirection _dir);

        Type type_; // Unnecessary? Maybe only have a type for containers to avoid multiple classes
        Split *split_;  // Leaf
        Node *preferedFocusTarget_{};   // Container?
        Node *parent_;  // Base
        QRectF geometry_;   // Leaf?
        qreal flexH_ = 1;   // Leaf?
        qreal flexV_ = 1;   // Leaf?
        std::vector<std::shared_ptr<Node>> children_;   // Container

        friend class SplitContainer;
    };











    struct NodeBase : public std::enable_shared_from_this<NodeBase> {
    protected:
        NodeBase();
        NodeBase(NodeContainer *_parent);

    public:
        virtual ~NodeBase() = default;

        NodeContainer *getParent() const;
        virtual bool isContainer() const = 0;

        // TODO: return an iterator to avoid having to search for its iter?
        virtual NodeBase *findNodeContainingSplit(const Split *_split) = 0;
        virtual bool isOrContainsNode(const NodeBase *_node) const;

        virtual void focusSplit() const = 0;
        virtual qreal getSize(bool _isVertical) const = 0;
        virtual void layout(const QRect &allottedArea,
                            float _scale,
                            bool addSpacing,
                            std::vector<DropRectPoly> &containerDropRects,
                            std::vector<DropRectPoly> &splitDropRects,
                            std::vector<ResizeRectPoly> &resizeRects) = 0;

        virtual NodeDescriptorPoly buildDescriptor() const = 0;
        virtual void initializeFromDescriptor(const NodeDescriptorPoly &_descriptor, SplitContainer *splitOwner) = 0;

    private:
        QRect geometry_;
        NodeContainer *parent_{};

        friend class SplitContainer;
    };

    struct NodeContainer final : public NodeBase {
        struct ContainerResizeView;

        NodeContainer();
        NodeContainer(NodeContainer *_parent);
        NodeContainer(NodeContainer &&other) noexcept;

        enum class Axis : bool { Horizontal, Vertical };

        const std::vector<std::shared_ptr<NodeBase>> &getChildren() const;
        std::vector<qreal> &getFlexWeights(); // TODO: remove; unused
        qreal getChildrensTotalFlex() const;
        bool isContainer() const final;
        bool isParallel(SplitDirection direction) const;
        bool isVertical() const;
        std::optional<const ContainerResizeView> createResizeView(size_t _nodeIndex);

        void fetchSplitNodes(std::vector<std::shared_ptr<NodeBase>> &outNodes) const;

        NodeBase *findNodeContainingSplit(const Split *_split) final;
        bool isOrContainsNode(const NodeBase *_node) const final;

        void appendSplit(Split *_split, SplitDirection _direction);
        void insertSplit(Split *_split, SplitDirection _direction, const NodeBase *relNode);
        void flattenChild(NodeContainer *subcontainer);
        PositionPoly releaseSplit(Split *_split);

        // Clamps the flex values ensuring they're never below 0
        void clamp();
        void focusSplit() const final;
        qreal getSize(bool _isVertical) const final;
        void layout(const QRect &allottedArea,
                    float _scale,
                    bool addSpacing,
                    std::vector<DropRectPoly> &containerDropRects,
                    std::vector<DropRectPoly> &splitDropRects,
                    std::vector<ResizeRectPoly> &resizeRects) final;
        void resetFlexWeights();
        void setAxis(SplitDirection _direction);

        NodeDescriptorPoly buildDescriptor() const final;
        void initializeFromDescriptor(const NodeDescriptorPoly &_descriptor, SplitContainer *splitOwner) final;

        struct ContainerResizeView {
            ContainerResizeView() = delete;

            /* Interface for container's member variables */
            QRect &area();
            qreal* sourceFlexRegister();
            qreal* neighborFlexRegister();
            Axis axis();

            /* Interface for container's member functions */
            void callResetFlexWeights();

        private:
            friend struct NodeContainer;

            ContainerResizeView(NodeContainer *_container, size_t _nodeIndex, const QRect &_area);

            // TODO: make these const if we can remove reusing memory for new handles in layout
            QRect effectiveArea_;
            NodeContainer* container_{};
            qreal* sourceFlexRegister_{}; // Register for node that has a resize handle
            qreal* neighborFlexRegister_{}; // Register for source's neighbor that is interlinked
            Axis axis_;
        };

    private:
        friend class SplitContainer;

        static constexpr qreal DEFAULT_FLEX = 1.0;

        NodeBase *preferedFocusTarget_{};
        Axis axis_{Axis::Horizontal};

        // Parallel vectors
        std::vector<std::shared_ptr<NodeBase>> children_;
        // TODO: Rename to flexes?
        std::vector<qreal> flexWeights_;


        void insertSplit(Split *_split,
                         SplitDirection _direction,
                         unsigned int _index);
    };

    struct NodeData final : public NodeBase {
        NodeData();
        NodeData(Split *_split, NodeContainer *_parent);

        Split *getSplit() const;
        bool isContainer() const final;
        NodeBase *findNodeContainingSplit(const Split *_split) final;

        qreal getSize(bool _isVertical) const final;
        void focusSplit() const final;
        void layout(const QRect &allottedArea,
                    float _scale,
                    bool addSpacing,
                    std::vector<DropRectPoly> &containerDropRects,
                    std::vector<DropRectPoly> &splitDropRects,
                    std::vector<ResizeRectPoly> &resizeRects) final;

        NodeDescriptorPoly buildDescriptor() const final;
        // TODO: constify split container; maybe static cast in Split constructor?
        void initializeFromDescriptor(const NodeDescriptorPoly &_descriptor, SplitContainer *splitOwner) final;

    private:
        friend class SplitContainer;

        Split *split_{};
    };

private:
    class DropOverlay final : public QWidget
    {
    public:
        DropOverlay(SplitContainer *_parent = nullptr);

        void setRects(std::vector<SplitContainer::DropRect> _rects);

        pajlada::Signals::NoArgSignal dragEnded;

    protected:
        void paintEvent(QPaintEvent *event) override;
        void dragEnterEvent(QDragEnterEvent *event) override;
        void dragMoveEvent(QDragMoveEvent *event) override;
        void dragLeaveEvent(QDragLeaveEvent *event) override;
        void dropEvent(QDropEvent *event) override;

    private:
        std::vector<DropRect> rects_;
        QPoint mouseOverPoint_;
        SplitContainer *parent_;
    };

    class DropOverlayPoly final : public QWidget
    {
    public:
        pajlada::Signals::NoArgSignal dragEnded;

        DropOverlayPoly(SplitContainer *_parent = nullptr);
        void setRects(std::vector<SplitContainer::DropRectPoly> _rects);

    protected:
        void dragEnterEvent(QDragEnterEvent *event) override;
        void dragMoveEvent(QDragMoveEvent *event) override;
        void dragLeaveEvent(QDragLeaveEvent *event) override;
        void dropEvent(QDropEvent *event) override;
        void paintEvent(QPaintEvent *event) override;

    private:
        SplitContainer *parent_;
        QPoint mouseOverPoint_;
        std::vector<DropRectPoly> rects_;

        // TODO: Remove this
        friend class SplitContainer;
    };

    class ResizeHandle final : public QWidget
    {
    public:
        SplitContainer *parent;
        Node *node{};

        void setVertical(bool isVertical);
        ResizeHandle(SplitContainer *_parent = nullptr);
        void paintEvent(QPaintEvent *event) override;
        void mousePressEvent(QMouseEvent *event) override;
        void mouseReleaseEvent(QMouseEvent *event) override;
        void mouseMoveEvent(QMouseEvent *event) override;
        void mouseDoubleClickEvent(QMouseEvent *event) override;

        friend class SplitContainer;

    private:
        void resetFlex();

        bool vertical_{};
        bool isMouseDown_ = false;
    };
    // NOTE: This should handle the resize rects of a NodeContainer
    class ResizeHandlePoly final : public QWidget
    {
    public:
        ResizeHandlePoly(SplitContainer *_parent,
                         NodeContainer::ContainerResizeView _containerView,
                         QRect _rect);

        void setVertical(bool isVertical);
        void setContainerView(const NodeContainer::ContainerResizeView &containerView);

        void mouseMoveEvent(QMouseEvent *event) override;
        void mousePressEvent(QMouseEvent *event) override;
        void mouseReleaseEvent(QMouseEvent *event) override;
        void mouseDoubleClickEvent(QMouseEvent *event) override;
        void paintEvent(QPaintEvent *event) override;

    private:
        friend class SplitContainer;

        NodeContainer::ContainerResizeView containerView_;
        SplitContainer *parent_{};
        bool isMouseDown_{false};
        bool vertical_{false}; // TODO: Make NodeContainer::Axis standard across SplitContainer?
                               //       Make a static isVertical function that takes an axis?

        void resetFlex();
    };

public:
    SplitContainer(Notebook *parent, bool isPolyMode = false);

    Split *appendNewSplit(bool openChannelNameDialog);

    struct InsertOptions {
        /// Position must be set alone, as if it's set it will override direction & relativeNode with its underlying values
        std::optional<Position> position{};

        /// Will be used to figure out the relative node, so relative node or position must not be set if using this
        Split *relativeSplit{nullptr};

        Node *relativeNode{nullptr};
        std::optional<SplitDirection> direction{};
    };

    struct TreePosition {
    private:
        struct DirectionalPositionBase {
            std::optional<SplitDirection> direction{std::nullopt};
        };

    public:
        // TODO: change inheritance to protected or private
        struct Root final : public DirectionalPositionBase {
        };
        // TODO: make these const members with constructors? These are only really used in place without modification,
        //       same as PositionPoly
        struct RelativeNode final : public DirectionalPositionBase {
            NodeBase *node{nullptr};
        };
        struct RelativeSplit final : public DirectionalPositionBase {
            Split *split{nullptr};
        };
    };
    using InsertPosition = std::variant<TreePosition::Root, TreePosition::RelativeNode, TreePosition::RelativeSplit>;

    // Insert split into the base node of this container
    // Default values for each field must be specified due to these bugs:
    //  - https://bugs.llvm.org/show_bug.cgi?id=36684
    //  - https://gcc.gnu.org/bugzilla/show_bug.cgi?id=96645
    void insertSplit(Split *split, InsertOptions &&options = InsertOptions{
                                       .position = std::nullopt,
                                       .relativeSplit = nullptr,
                                       .relativeNode = nullptr,
                                       .direction = std::nullopt,
                                   });

    // TODO: constify split
    // TODO: set default of pos to TreePosition::Root{}
    void insertSplitPoly(Split *split,
                         InsertPosition pos);

    // Returns a pointer to the selected split
    Split *getSelectedSplit() const;
    Position releaseSplit(Split *split);
    PositionPoly releaseSplitPoly(Split *split);

    void deleteSplit(Split *split);

    void selectNextSplit(SplitDirection direction);
    void setSelected(Split *split);

    std::vector<Split *> getSplits() const;

    void refreshTab();

    NotebookTab *getTab() const;
    Node *getBaseNode();

    void setTab(NotebookTab *tab);
    void hideResizeHandles();
    void resetMouseStatus();

    NodeDescriptor buildDescriptor() const;
    void applyFromDescriptor(const NodeDescriptor &rootNode);

    NodeDescriptorPoly buildDescriptorPoly() const;
    void applyFromDescriptorPoly(const NodeDescriptorPoly &rootNodeDescriptor);

    void mapToPoly();

    void popup();
    bool isPolyMode() {return this->testingPolyMode_;};

protected:
    void paintEvent(QPaintEvent *event) override;

    void focusInEvent(QFocusEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

    void dragEnterEvent(QDragEnterEvent *event) override;

    void resizeEvent(QResizeEvent *event) override;

private:
    NodeDescriptor buildDescriptorRecursively(const Node *currentNode) const;
    void applyFromDescriptorRecursively(const NodeDescriptor &rootNode,
                                        Node *baseNode);

    std::shared_ptr<NodeBase> mapToPolyRecurse(const std::shared_ptr<Node> &currentNode) const;

    void layout();
    void layoutPoly();

    void selectSplitRecursive(Node *node, SplitDirection direction);
    void selectSplitRecursivePoly(NodeBase *node, SplitDirection direction);

    void focusSplitRecursive(Node *node);

    void setPreferedTargetRecursive(Node *node);
    void setPreferedTargetRecursivePoly(NodeBase *node);

    void paintSplitBorder(Node *node, QPainter *painter);
    void paintSplitBorderPoly(QPainter *painter);

    void addSplit(Split *split);

    Split *getTopRightSplit(Node &node);
    Split *getTopRightSplitPoly(NodeContainer *container);

    void refreshTabTitle();
    void refreshTabLiveStatus();

    static constexpr SplitDirection DEFAULT_SPLIT_DIRECTION = SplitDirection::Right;

    std::vector<DropRect> dropRects_;
    std::vector<DropRectPoly> dropRectsPoly_;

    DropOverlay overlay_;
    DropOverlayPoly overlayPoly_;
    std::vector<std::unique_ptr<ResizeHandle>> resizeHandles_;
    std::vector<std::unique_ptr<ResizeHandlePoly>> resizeHandlesPoly_;

    QPoint mouseOverPoint_;

    std::shared_ptr<Node> baseNode_;
    std::shared_ptr<NodeContainer> baseNodePoly_;
    Split *selected_{};
    Split *topRight_{};
    bool disableLayouting_{};
    bool testingPolyMode_{false};

    NotebookTab *tab_;
    std::vector<Split *> splits_;

    std::unordered_map<Split *, pajlada::Signals::SignalHolder>
        connectionsPerSplit_;

    pajlada::Signals::SignalHolder signalHolder_;

    // Specifies whether the user is currently dragging something over this container
    bool isDragging_ = false;
};

}  // namespace chatterino

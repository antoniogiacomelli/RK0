#!/usr/bin/env python3
"""Standalone RK0 trace viewer. Run: python viewer.py capture.log"""
from __future__ import annotations

import argparse
from bisect import bisect_left, bisect_right
from collections import defaultdict
from html import escape
import math
import os
from pathlib import Path
import sys

if "--screenshot" in sys.argv:
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QAbstractTableModel, QEvent, QModelIndex, QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QFont, QFontDatabase, QKeySequence, QPainter, QPalette, QPen
from PySide6.QtWidgets import (
    QApplication, QComboBox, QFileDialog, QGroupBox, QHBoxLayout, QHeaderView,
    QLabel, QLineEdit, QMainWindow, QMessageBox, QPlainTextEdit,
    QPushButton, QScrollArea, QSplitter, QStyle, QStyleFactory, QTabWidget,
    QTableView, QTableWidget, QTableWidgetItem, QTextBrowser, QToolBar, QToolTip,
    QVBoxLayout, QWidget,
)

from serial_console import SerialConsole
from trace_data import Event, Trace, export_csv, load_trace, parse_trace

CHROME, PAPER, STRIPE = "#d6d7d9", "#ffffff", "#f2f3f4"
BORDER, GRID, MUTED, TEXT = "#a4a7ab", "#dce0e3", "#4c5157", "#202328"
SELECTION = "#183e73"
GREEN, PURPLE, BROWN, RED, BLUE = "#2d674f", "#634884", "#8a5222", "#943634", "#355c83"


def configure_appearance(app: QApplication) -> None:
    style = QStyleFactory.create("Windows") or QStyleFactory.create("Fusion")
    if style is not None:
        app.setStyle(style)

    families = set(QFontDatabase.families())
    family = next((name for name in ("Tahoma", "Segoe UI", "Arial") if name in families), app.font().family())
    font = QFont(family)
    font.setPointSize(10)
    app.setFont(font)

    role = QPalette.ColorRole
    palette = QPalette(QColor(CHROME))
    for key, value in {
        role.Window: CHROME, role.Button: CHROME, role.Base: PAPER, role.AlternateBase: STRIPE,
        role.WindowText: TEXT, role.ButtonText: TEXT, role.Text: TEXT, role.PlaceholderText: MUTED,
        role.Light: PAPER, role.Midlight: "#e6e7e8", role.Mid: BORDER, role.Dark: "#777b80",
        role.Shadow: "#55585e", role.Highlight: SELECTION, role.HighlightedText: PAPER,
        role.ToolTipBase: "#fffde8", role.ToolTipText: TEXT,
    }.items():
        palette.setColor(key, QColor(value))
    for key in (role.WindowText, role.ButtonText, role.Text):
        palette.setColor(QPalette.ColorGroup.Disabled, key, QColor("#777b80"))
    app.setPalette(palette)


def color_for(event: Event) -> str:
    if event.kind == "priority":
        return PURPLE
    if event.kind == "overrun":
        return BROWN
    if event.result not in (None, 0):
        return RED
    if event.operation.upper() in ("LOCK", "UNLOCK", "LOCKBLK"):
        return BLUE
    if event.operation.upper() in ("CALL", "ACCEPT", "DONE"):
        return BROWN
    return GREEN


def muted_label(text: str) -> QLabel:
    widget = QLabel(text)
    palette = widget.palette()
    palette.setColor(QPalette.ColorRole.WindowText, QColor(MUTED))
    widget.setPalette(palette)
    return widget


class EventModel(QAbstractTableModel):
    HEADERS = ["Tick", "Actor seq", "Actor", "Subject", "Operation", "Result", "Value / priority", "Line"]

    def __init__(self, parent=None):
        super().__init__(parent)
        self.events: list[Event] = []

    def set_events(self, events: list[Event]) -> None:
        self.beginResetModel()
        self.events = events
        self.endResetModel()

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.events)

    def columnCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.HEADERS)

    def headerData(self, section, orientation, role=Qt.ItemDataRole.DisplayRole):
        if role == Qt.ItemDataRole.DisplayRole and orientation == Qt.Orientation.Horizontal:
            return self.HEADERS[section]
        return None

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        event = self.events[index.row()]
        if role == Qt.ItemDataRole.DisplayRole:
            return (f"{event.tick:,}", str(event.actor_seq), event.actor, event.subject,
                    event.operation, "—" if event.result is None else str(event.result),
                    event.summary, str(event.line))[index.column()]
        if role == Qt.ItemDataRole.ForegroundRole and index.column() in (4, 6):
            return QColor(color_for(event))
        if role == Qt.ItemDataRole.TextAlignmentRole and index.column() in (0, 1, 5, 7):
            return Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter
        if role == Qt.ItemDataRole.ToolTipRole:
            return f"{event.track}\n{event.source}, line/record {event.line}\nActor seq is a per-task event counter."
        return None


class CopyTable(QTableView):
    def keyPressEvent(self, event):
        if event.matches(QKeySequence.StandardKey.Copy):
            indexes = sorted(self.selectionModel().selectedIndexes(), key=lambda i: (i.row(), i.column()))
            rows = defaultdict(list)
            for index in indexes:
                rows[index.row()].append(str(index.data() or ""))
            QApplication.clipboard().setText("\n".join("\t".join(row) for row in rows.values()))
        else:
            super().keyPressEvent(event)


class Timeline(QWidget):
    selected = Signal(object)
    range_changed = Signal(str)
    LEFT, ROW, TOP = 178, 52, 26

    def __init__(self):
        super().__init__()
        self.events: list[Event] = []
        self.lanes: list[tuple[str, list[Event], list[int]]] = []
        self.start, self.end = 0.0, 100.0
        self.full_start, self.full_end = 0.0, 100.0
        self.current: Event | None = None
        self.points: list[tuple[QPointF, Event]] = []
        self.drag = None
        self.measure: tuple[float, float] | None = None
        self.setMouseTracking(True)
        self.setMinimumWidth(520)

    def set_events(self, events: list[Event], by_actor: bool = False, reset: bool = True) -> None:
        self.events = events
        groups = defaultdict(list)
        for event in events:
            groups[event.actor if by_actor else event.track].append(event)
        self.lanes = []
        for name, group in sorted(groups.items(), key=lambda entry: (not entry[0].startswith("task/"), entry[0].lower())):
            ordered = sorted(group, key=lambda event: event.tick)  # Stable; does not claim cross-task sub-tick order.
            self.lanes.append((name, ordered, [event.tick for event in ordered]))
        if reset:
            self.fit()
        self.setMinimumHeight(max(220, self.TOP + len(self.lanes) * self.ROW + 28))
        self.update()

    def fit(self):
        if self.events:
            first, last = min(e.tick for e in self.events), max(e.tick for e in self.events)
            margin = max((last - first) * .045, .5)
            self.full_start, self.full_end = first - margin, last + margin
        else:
            self.full_start, self.full_end = 0, 100
        self.start, self.end = self.full_start, self.full_end
        self.measure = None
        self._changed()

    def _changed(self):
        self.range_changed.emit(f"{max(0, self.start):,.2f} – {self.end:,.2f} ticks")
        self.update()

    def zoom(self, factor: float, center: float | None = None):
        center = (self.start + self.end) / 2 if center is None else center
        old_span = self.end - self.start
        new_span = min(max(old_span / factor, .02), max(self.full_end - self.full_start, 1) * 2)
        fraction = (center - self.start) / old_span
        self.start = center - fraction * new_span
        self.end = self.start + new_span
        self._changed()

    def x_at(self, tick: float) -> float:
        return self.LEFT + (tick - self.start) / (self.end - self.start) * max(self.width() - self.LEFT - 24, 1)

    def tick_at(self, x: float) -> float:
        return self.start + (x - self.LEFT) / max(self.width() - self.LEFT - 24, 1) * (self.end - self.start)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor(PAPER))
        first_lane = max(0, (event.rect().top() - self.TOP) // self.ROW)
        end_lane = min(len(self.lanes), (event.rect().bottom() - self.TOP) // self.ROW + 1)
        for lane in range(first_lane, end_lane):
            if lane % 2:
                painter.fillRect(0, self.TOP + lane * self.ROW, self.width(), self.ROW, QColor(STRIPE))
        painter.fillRect(0, 0, self.width(), self.TOP, QColor(CHROME))
        painter.setFont(self.font())
        painter.setPen(QColor(TEXT))
        painter.drawText(QRectF(8, 0, self.LEFT - 16, self.TOP),
                         Qt.AlignmentFlag.AlignVCenter, "Track")
        painter.setPen(QColor(BORDER))
        painter.drawLine(0, self.TOP - 1, self.width(), self.TOP - 1)
        painter.drawLine(self.LEFT - 1, 0, self.LEFT - 1, self.height())
        span = self.end - self.start
        raw_step = span / max((self.width() - self.LEFT) / 115, 2)
        magnitude = 10 ** math.floor(math.log10(max(raw_step, .000001)))
        step = next(v * magnitude for v in (1, 2, 5, 10) if v * magnitude >= raw_step)
        tick = math.ceil(self.start / step) * step
        while tick <= self.end:
            x = self.x_at(tick)
            painter.setPen(QColor(GRID))
            painter.drawLine(QPointF(x, self.TOP), QPointF(x, self.height() - 24))
            painter.setPen(QColor(MUTED))
            text = f"{tick:,.0f}" if step >= 1 else f"{tick:.3f}"
            painter.save()
            painter.setClipRect(QRectF(self.LEFT, 0, self.width() - self.LEFT, self.TOP))
            painter.drawText(QRectF(x - 45, 0, 90, self.TOP), Qt.AlignmentFlag.AlignCenter, text)
            painter.restore()
            tick += step
        self.points = []
        for lane in range(first_lane, end_lane):
            name, group, ticks = self.lanes[lane]
            top = self.TOP + lane * self.ROW
            painter.setPen(QColor(GRID))
            painter.drawLine(0, top + self.ROW - 1, self.width(), top + self.ROW - 1)
            painter.setPen(QColor(TEXT))
            short_name = painter.fontMetrics().elidedText(name, Qt.TextElideMode.ElideRight, self.LEFT - 16)
            painter.drawText(QRectF(8, top + 4, self.LEFT - 16, 19), short_name)
            painter.setPen(QColor(MUTED))
            painter.drawText(8, top + 38, f"{len(group):,} records")
            baseline = top + 23
            painter.setPen(QColor(BORDER))
            painter.drawLine(QPointF(self.LEFT, baseline), QPointF(self.width() - 24, baseline))
            painter.save()
            painter.setClipRect(QRectF(self.LEFT - 4, top, self.width() - self.LEFT, self.ROW))
            lo, hi = bisect_left(ticks, self.start), bisect_right(ticks, self.end)
            occupancy = defaultdict(int)
            previous_label_end = -math.inf
            # Dense traces draw one marker per pixel and retain every record in the table.
            dense = hi - lo > max(self.width(), 1) * 3
            drawn_pixels = set()
            for entry in group[lo:hi]:
                x = self.x_at(entry.tick)
                pixel = round(x)
                if dense and pixel in drawn_pixels:
                    continue
                drawn_pixels.add(pixel)
                level = occupancy[pixel] % 3
                occupancy[pixel] += 1
                y = baseline + (0, -10, 10)[level]
                self.points.append((QPointF(x, y), entry))
                col = QColor(color_for(entry))
                if entry is self.current:
                    painter.setBrush(QColor(PAPER))
                    painter.setPen(QPen(QColor(SELECTION), 1))
                    painter.drawRect(QRectF(x - 6, y - 6, 12, 12))
                painter.fillRect(QRectF(x - 3, y - 4, 7, 8), col)
                caption = f"{entry.old}→{entry.new}" if entry.kind == "priority" else entry.operation
                width = painter.fontMetrics().horizontalAdvance(caption)
                if x - width / 2 > previous_label_end + 12:
                    painter.setPen(col)
                    painter.drawText(QRectF(x - width / 2, top + 35, width + 4, 16), caption)
                    previous_label_end = x + width / 2
            painter.restore()
        if not self.lanes:
            painter.setPen(QColor(MUTED))
            painter.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter, "No events match the current filters.")
        if self.measure:
            a, b = self.measure
            x1, x2 = self.x_at(min(a, b)), self.x_at(max(a, b))
            painter.save()
            painter.setClipRect(QRectF(self.LEFT, 0, self.width() - self.LEFT, self.height()))
            overlay = QColor(SELECTION)
            overlay.setAlpha(32)
            painter.fillRect(QRectF(x1, self.TOP, max(x2 - x1, 1), self.height() - self.TOP - 24), overlay)
            painter.setPen(QPen(QColor(SELECTION), 1, Qt.PenStyle.DashLine))
            for x in (x1, x2):
                painter.drawLine(QPointF(x, self.TOP), QPointF(x, self.height() - 24))
            painter.setPen(QColor(SELECTION))
            painter.drawText(QRectF(self.LEFT + 8, self.height() - 25, 500, 22), f"Selected interval: {abs(b - a):,.3f} ticks")
            painter.restore()
        painter.end()

    def wheelEvent(self, event):
        if event.modifiers() & Qt.KeyboardModifier.ControlModifier or event.position().x() >= self.LEFT:
            self.zoom(1.25 if event.angleDelta().y() > 0 else .8, self.tick_at(event.position().x()))
            event.accept()
        else:
            event.ignore()

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton and event.position().x() >= self.LEFT:
            self.drag = (event.position(), self.start, self.end, bool(event.modifiers() & Qt.KeyboardModifier.ShiftModifier))
            if self.drag[3]:
                tick = self.tick_at(event.position().x())
                self.measure = (tick, tick)

    def mouseMoveEvent(self, event):
        if self.drag:
            point, start, end, measure = self.drag
            if measure:
                self.measure = (self.tick_at(point.x()), self.tick_at(event.position().x()))
            else:
                delta = (event.position().x() - point.x()) / max(self.width() - self.LEFT - 24, 1) * (end - start)
                self.start, self.end = start - delta, end - delta
            self._changed()
            return
        near = self._nearest(event.position())
        if near:
            QToolTip.showText(event.globalPosition().toPoint(),
                             f"{near.operation} · {near.subject}\nTick {near.tick} · {near.actor} #{near.actor_seq}\n{near.summary}", self)
        else:
            QToolTip.hideText()

    def _nearest(self, pos: QPointF) -> Event | None:
        nearest = min(self.points, key=lambda pair: (pair[0] - pos).manhattanLength(), default=None)
        if nearest and (nearest[0] - pos).manhattanLength() < 16:
            return nearest[1]
        return None

    def mouseReleaseEvent(self, event):
        if self.drag and not self.drag[3] and (event.position() - self.drag[0]).manhattanLength() < 5:
            selected = self._nearest(event.position())
            if selected:
                self.selected.emit(selected)
        self.drag = None


class MainWindow(QMainWindow):
    def __init__(self, path: Path | None = None):
        super().__init__()
        self.setWindowTitle("RK0 Trace Studio")
        self.resize(1260, 790)
        self.setMinimumSize(980, 620)
        self.setAcceptDrops(True)
        self.trace = Trace()
        self.filtered: list[Event] = []
        self.current_path: Path | None = None
        self.serial_console: SerialConsole | None = None

        menu_bar = self.menuBar()
        menu_bar.setNativeMenuBar(False)
        files = menu_bar.addMenu("&File")
        open_action = files.addAction("&Open trace…", QKeySequence.StandardKey.Open, self.open_dialog)
        capture_action = files.addAction("&Capture Trace…", self.open_serial_console)
        export_action = files.addAction("&Export CSV…", QKeySequence("Ctrl+E"), self.export_dialog)
        files.addSeparator()
        files.addAction("E&xit", QKeySequence.StandardKey.Quit, self.close)
        view = menu_bar.addMenu("&View")
        view.addAction("&KTrace Terminal…", self.open_serial_console)
        view.addSeparator()

        actions = QToolBar("Capture", self)
        actions.setMovable(False)
        actions.setFloatable(False)
        actions.setToolButtonStyle(Qt.ToolButtonStyle.ToolButtonTextBesideIcon)
        open_action.setIcon(self.style().standardIcon(QStyle.StandardPixmap.SP_DialogOpenButton))
        capture_action.setIcon(self.style().standardIcon(QStyle.StandardPixmap.SP_ArrowDown))
        export_action.setIcon(self.style().standardIcon(QStyle.StandardPixmap.SP_DialogSaveButton))
        actions.addAction(open_action)
        actions.addAction(capture_action)
        actions.addAction(export_action)
        actions.addSeparator()
        self.file_label = QLabel()
        self.file_label.setContentsMargins(6, 0, 6, 0)
        self.file_label.setTextFormat(Qt.TextFormat.PlainText)
        actions.addWidget(self.file_label)
        self.addToolBar(actions)

        self.capture_stats = QLabel()
        self.capture_stats.setContentsMargins(6, 0, 6, 0)
        self.statusBar().addPermanentWidget(self.capture_stats)

        root = QWidget()
        self.setCentralWidget(root)
        layout = QVBoxLayout(root)
        layout.setContentsMargins(6, 6, 6, 3)
        layout.setSpacing(6)

        controls = QHBoxLayout()
        self.search = QLineEdit()
        self.search.setPlaceholderText("Task, object, or operation")
        self.search.setClearButtonEnabled(True)
        self.search.textChanged.connect(self.apply_filters)
        filter_label = QLabel("&Filter")
        filter_label.setBuddy(self.search)
        controls.addWidget(filter_label)
        controls.addWidget(self.search, 1)
        self.kind_filter = QComboBox()
        self.kind_filter.addItems(["All event types", "Object events", "Priority changes", "Overruns"])
        self.kind_filter.currentIndexChanged.connect(self.apply_filters)
        type_label = QLabel("Event &type")
        type_label.setBuddy(self.kind_filter)
        controls.addWidget(type_label)
        controls.addWidget(self.kind_filter)
        self.grouping = QComboBox()
        self.grouping.addItems(["Object / subject tracks", "Actor tracks"])
        self.grouping.currentIndexChanged.connect(self.apply_filters)
        group_label = QLabel("&Group by")
        group_label.setBuddy(self.grouping)
        controls.addWidget(group_label)
        controls.addWidget(self.grouping)
        layout.addLayout(controls)

        workspace = QSplitter(Qt.Orientation.Horizontal)
        layout.addWidget(workspace, 1)
        self.tabs = QTabWidget()
        workspace.addWidget(self.tabs)
        timeline_page = QWidget()
        timeline_layout = QVBoxLayout(timeline_page)
        timeline_layout.setContentsMargins(4, 4, 4, 2)
        timeline_layout.setSpacing(4)
        zoom_bar = QHBoxLayout()
        zoom_bar.setSpacing(4)
        self.range_label = muted_label("")
        zoom_bar.addWidget(self.range_label)
        zoom_bar.addStretch()
        zoom_bar.addWidget(QLabel("Zoom"))
        self.timeline = Timeline()
        for text, slot in (("−", lambda: self.timeline.zoom(.8)), ("+", lambda: self.timeline.zoom(1.25)), ("Fit", self.timeline.fit)):
            button = QPushButton(text)
            button.setFixedWidth(40 if text == "Fit" else 28)
            button.clicked.connect(slot)
            zoom_bar.addWidget(button)
        timeline_layout.addLayout(zoom_bar)
        view.addAction("Zoom &in", lambda: self.timeline.zoom(1.25))
        view.addAction("Zoom &out", lambda: self.timeline.zoom(.8))
        view.addAction("&Fit trace", QKeySequence("F"), self.timeline.fit)
        split = QSplitter(Qt.Orientation.Vertical)
        self.scroll = QScrollArea()
        self.scroll.setWidgetResizable(True)
        self.scroll.setWidget(self.timeline)
        split.addWidget(self.scroll)
        self.model = EventModel(self)
        self.table = CopyTable()
        self.table.setModel(self.model)
        self.table.setSelectionBehavior(QTableView.SelectionBehavior.SelectRows)
        self.table.setSelectionMode(QTableView.SelectionMode.SingleSelection)
        self.table.setAlternatingRowColors(True)
        self.table.verticalHeader().hide()
        self.table.verticalHeader().setDefaultSectionSize(22)
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(3, QHeaderView.ResizeMode.Stretch)
        self.table.selectionModel().currentRowChanged.connect(self.table_selected)
        split.addWidget(self.table)
        split.setSizes([350, 255])
        split.setStretchFactor(0, 1)
        split.setStretchFactor(1, 1)
        timeline_layout.addWidget(split, 1)
        hint = muted_label("Wheel to zoom   |   Drag to pan   |   Shift-drag to measure")
        hint.setContentsMargins(4, 2, 4, 2)
        timeline_layout.addWidget(hint)
        self.tabs.addTab(timeline_page, "Timeline")

        self.snapshots = QTabWidget()
        self.tabs.addTab(self.snapshots, "Snapshots")
        self.diagnostics = QPlainTextEdit()
        self.diagnostics.setReadOnly(True)
        self.tabs.addTab(self.diagnostics, "Capture notes")
        self.source = QPlainTextEdit()
        self.source.setReadOnly(True)
        source_font = (QFont("Courier New") if "Courier New" in QFontDatabase.families()
                       else QFontDatabase.systemFont(QFontDatabase.SystemFont.FixedFont))
        source_font.setPointSize(10)
        self.source.setFont(source_font)
        self.tabs.addTab(self.source, "Source")

        inspector = QGroupBox("Event Inspector")
        inspector.setMinimumWidth(232)
        box = QVBoxLayout(inspector)
        box.setContentsMargins(8, 12, 8, 8)
        box.setSpacing(5)
        self.inspector_title = QLabel("Select a record")
        title_font = self.inspector_title.font()
        title_font.setBold(True)
        self.inspector_title.setFont(title_font)
        self.inspector_title.setWordWrap(True)
        box.addWidget(self.inspector_title)
        self.inspector_subject = muted_label("Click the timeline or event table")
        self.inspector_subject.setTextFormat(Qt.TextFormat.PlainText)
        self.inspector_subject.setWordWrap(True)
        box.addWidget(self.inspector_subject)
        self.details = QTextBrowser()
        self.details.setOpenExternalLinks(False)
        self.details.document().setDocumentMargin(0)
        box.addWidget(self.details, 1)
        foot = muted_label("Actor sequences are per task. Events at the same tick may overlap.")
        foot.setWordWrap(True)
        box.addWidget(foot)
        workspace.addWidget(inspector)
        workspace.setSizes([1000, 245])
        workspace.setStretchFactor(0, 1)
        workspace.setStretchFactor(1, 0)
        self.timeline.selected.connect(self.select_event)
        self.timeline.range_changed.connect(self.range_label.setText)

        self.open_path(path or Path(__file__).parent / "examples" / "demo_trace.log")

    def open_dialog(self):
        path, _ = QFileDialog.getOpenFileName(self, "Open RK0 trace", "", "Trace files (*.log *.txt *.bin *.rktr);;All files (*)")
        if path:
            self.open_path(Path(path))

    def open_serial_console(self):
        if self.serial_console is None:
            self.serial_console = SerialConsole(self)
            self.serial_console.captured.connect(self.open_serial_capture)
        self.serial_console.show()
        self.serial_console.raise_()
        self.serial_console.activateWindow()

    def open_serial_capture(self, data: bytes, port: str):
        self.show_trace(parse_trace(data, f"Serial capture ({port})"))

    def open_path(self, path: Path):
        try:
            trace = load_trace(path)
        except OSError as exc:
            QMessageBox.warning(self, "Cannot open trace", str(exc))
            return
        self.show_trace(trace, path)

    def show_trace(self, trace: Trace, path: Path | None = None):
        self.current_path = path
        self.trace = trace
        self.search.clear()
        self.kind_filter.setCurrentIndex(0)
        demo = "Demo (synthetic)   |   " if trace.demo else ""
        self.file_label.setText(f"{demo}{trace.name}")
        self.file_label.setToolTip(str(path) if path is not None else trace.name)
        ticks = [event.tick for event in trace.events]
        span = f"{max(ticks) - min(ticks):,} tick span" if ticks else "— tick span"
        priorities = sum(event.kind == "priority" for event in trace.events)
        self.capture_stats.setText(
            f"{len(trace.events):,} records   |   {priorities:,} priority changes   |   "
            f"{len({event.actor for event in trace.events}):,} actors   |   {span}"
        )
        notes = list(trace.diagnostics)
        notes += ["Reading this capture",
                  "• TICK is a raw kernel tick. No CPU frequency or tick rate is assumed.",
                  "• CYCLE / actor_seq is an event ordinal belonging to the actor task, not a hardware cycle count.",
                  "• Separate object histories do not establish cross-task event order within a tick.",
                  "• RKTR frames persist evicted history records. Combine with tail history output if you need the retained tail.",
                  "• Every recognised row is retained. Repeated dumps can repeat records.",
                  "• Snapshots describe a console observation; they are not task-switch history.",
                  "• Markers show recorded events. This viewer does not infer task execution durations or message correlations."]
        if trace.demo:
            notes.insert(0, "Demonstration only: synthetic input, not a hardware recording or measured result.")
        self.diagnostics.setPlainText("\n\n".join(notes))
        self.tabs.setTabText(2, f"Capture notes ({len(trace.diagnostics)})" if trace.diagnostics else "Capture notes")
        text = trace.raw[:2_000_000]
        if len(trace.raw) > len(text):
            text += "\n\n[Source preview limited to 2,000,000 characters; parser used the complete file.]"
        self.source.setPlainText(text)
        self.snapshots.clear()
        for number, snapshot in enumerate(trace.snapshots, 1):
            table = QTableWidget(len(snapshot.rows), len(snapshot.headers))
            table.setHorizontalHeaderLabels(snapshot.headers)
            table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
            table.setAlternatingRowColors(True)
            table.verticalHeader().hide()
            for row, values in enumerate(snapshot.rows):
                for col, value in enumerate(values):
                    table.setItem(row, col, QTableWidgetItem(value))
            table.resizeColumnsToContents()
            self.snapshots.addTab(table, f"{snapshot.title} · line {snapshot.line}")
        if not trace.snapshots:
            empty = muted_label("This capture contains no console snapshots.")
            empty.setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.snapshots.addTab(empty, "Snapshots")
        self.apply_filters()
        preferred = next((event for event in self.filtered if event.kind == "priority"), None)
        if preferred is None and self.filtered:
            preferred = self.filtered[0]
        if preferred:
            self.select_event(preferred)

    def apply_filters(self, *_):
        query = self.search.text().lower().split()
        kind = (None, "object", "priority", "overrun")[self.kind_filter.currentIndex()]
        self.filtered = [event for event in self.trace.events
                         if (kind is None or event.kind == kind)
                         and all(term in f"{event.actor} {event.track} {event.operation} {event.kind} {event.summary}".lower() for term in query)]
        self.filtered.sort(key=lambda event: event.tick)
        self.model.set_events(self.filtered)
        self.timeline.current = None
        self.timeline.set_events(self.filtered, self.grouping.currentIndex() == 1)
        self.inspector_title.setText("Select a record")
        self.inspector_subject.setText(f"{len(self.filtered):,} matching records")
        self.details.clear()
        self.statusBar().showMessage(f"{len(self.filtered):,} events shown   |   {len(self.trace.snapshots)} snapshots")

    def table_selected(self, index, _previous):
        if index.isValid() and index.row() < len(self.filtered):
            self.inspect(self.filtered[index.row()])

    def select_event(self, event: Event):
        row = next((i for i, candidate in enumerate(self.filtered) if candidate is event), -1)
        if row >= 0:
            self.table.selectRow(row)
            self.table.scrollTo(self.model.index(row, 0), QTableView.ScrollHint.PositionAtCenter)
        self.inspect(event)

    def inspect(self, event: Event):
        self.timeline.current = event
        self.timeline.update()
        self.inspector_title.setText(event.operation)
        self.inspector_subject.setText(event.track)
        entries = [("Kernel tick", f"{event.tick:,}"), ("Actor", event.actor),
                   ("Actor sequence", str(event.actor_seq)), ("Record type", event.kind)]
        if event.kind == "priority":
            entries += [("Effective priority", f"{event.old} → {event.new}"), ("Nominal priority", str(event.nominal))]
        if event.result is not None:
            entries.append(("Result code", str(event.result)))
        if event.value is not None:
            entries.append(("Recorded value", str(event.value)))
        if event.frame_seq is not None:
            entries.append(("Frame sequence", str(event.frame_seq)))
        for key, value in event.extra.items():
            entries.append((key.replace("_", " ").capitalize(), str(value)))
        entries += [("Source", event.source), ("Line / record", str(event.line))]
        rows = [f'<tr><td width="48%" bgcolor="{STRIPE}" valign="top">{escape(key)}</td>'
                f'<td valign="top">{escape(value)}</td></tr>' for key, value in entries]
        self.details.setHtml('<table width="100%" cellspacing="0" cellpadding="4">' + "".join(rows) + "</table>")

    def export_dialog(self):
        path, _ = QFileDialog.getSaveFileName(self, "Export visible events", "rk0-events.csv", "CSV files (*.csv)")
        if path:
            try:
                export_csv(path, self.filtered)
                self.statusBar().showMessage(f"Exported {len(self.filtered):,} visible events to {path}")
            except OSError as exc:
                QMessageBox.warning(self, "Cannot export", str(exc))

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls() and event.mimeData().urls()[0].isLocalFile():
            event.acceptProposedAction()

    def dropEvent(self, event):
        self.open_path(Path(event.mimeData().urls()[0].toLocalFile()))
        event.acceptProposedAction()

    def closeEvent(self, event):
        if self.serial_console is not None:
            self.serial_console.close()
        super().closeEvent(event)


def main() -> int:
    parser = argparse.ArgumentParser(description="Explore existing RK0 trace output in a Qt desktop viewer.")
    parser.add_argument("trace", nargs="?", type=Path, help="console log or raw RKTR v1 capture; omitted = labelled demo")
    parser.add_argument("--screenshot", type=Path, help="render a PNG preview and exit")
    args = parser.parse_args()
    app = QApplication(sys.argv[:1])
    app.setApplicationName("RK0 Trace Studio")
    app.setOrganizationName("RK0")
    configure_appearance(app)
    window = MainWindow(args.trace)
    window.show()
    if args.screenshot:
        def capture():
            if not window.grab().save(str(args.screenshot)):
                print(f"Cannot save screenshot: {args.screenshot}", file=sys.stderr)
                app.exit(1)
            else:
                app.quit()
        QTimer.singleShot(350, capture)
    result = app.exec()
    window.close()
    window.deleteLater()
    app.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    return result


if __name__ == "__main__":
    raise SystemExit(main())

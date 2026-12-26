"""Interactive RK0 serial console and post-run capture."""
from __future__ import annotations

import sys
from codecs import getincrementaldecoder
from pathlib import Path

from PySide6.QtCore import Qt, QTimer, Signal
from PySide6.QtGui import QFontDatabase, QTextCursor
from PySide6.QtWidgets import (
    QComboBox, QDialog, QFileDialog, QHBoxLayout, QLabel, QLineEdit, QPlainTextEdit,
    QPushButton, QTabWidget, QVBoxLayout,
)

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    serial = None
    list_ports = None


CAPTURE_BEGIN = b"KTRACE_CAPTURE_BEGIN\r\n"
CAPTURE_END = b"KTRACE_CAPTURE_END\r\n"
CAPTURE_UNSUPPORTED = b"unknown command 'capture'"
COMMAND_TAG = b"\x1e"
REPLY_MAGIC = COMMAND_TAG + b"KTR"
REPLY_HEADER_SIZE = len(REPLY_MAGIC) + 2
REPLY_MAX_SIZE = 255


class SerialOutput:
    """Separate length-prefixed KTrace replies from ordinary UART bytes."""

    def __init__(self):
        self.buffer = bytearray()

    def feed(self, chunk: bytes) -> tuple[bytearray, bytearray]:
        self.buffer.extend(chunk)
        raw, replies = bytearray(), bytearray()
        while self.buffer:
            start = self.buffer.find(REPLY_MAGIC)
            if start < 0:
                # Keep a partial marker for the next read.
                end = len(self.buffer)
                for size in range(len(REPLY_MAGIC) - 1, 0, -1):
                    if self.buffer.endswith(REPLY_MAGIC[:size]):
                        end -= size
                        break
                raw.extend(self.buffer[:end])
                del self.buffer[:end]
                break
            raw.extend(self.buffer[:start])
            del self.buffer[:start]
            if len(self.buffer) < REPLY_HEADER_SIZE:
                break
            size = int.from_bytes(self.buffer[len(REPLY_MAGIC):REPLY_HEADER_SIZE], "little")
            if not 0 < size <= REPLY_MAX_SIZE:
                raw.append(self.buffer[0])
                del self.buffer[0]
                continue
            end = REPLY_HEADER_SIZE + size
            if len(self.buffer) < end:
                break
            replies.extend(self.buffer[REPLY_HEADER_SIZE:end])
            del self.buffer[:end]
        return raw, replies


class SerialConsole(QDialog):
    captured = Signal(bytes, str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowTitle("KTrace Terminal")
        self.resize(770, 480)
        self.connection = None
        self.pending: bytearray | None = None
        self.last_capture: bytes | None = None
        self.serial_output = SerialOutput()
        self.raw_decoder = getincrementaldecoder("utf-8")("replace")
        self.reply_decoder = getincrementaldecoder("utf-8")("replace")
        self.framed_replies = False

        root = QVBoxLayout(self)
        controls = QHBoxLayout()
        controls.addWidget(QLabel("Port"))
        self.port = QComboBox()
        self.port.setEditable(True)
        controls.addWidget(self.port, 1)
        self.refresh_button = QPushButton("Refresh")
        self.refresh_button.clicked.connect(self.refresh_ports)
        controls.addWidget(self.refresh_button)
        controls.addWidget(QLabel("Baud"))
        self.baud = QComboBox()
        self.baud.setEditable(True)
        self.baud.addItems(["9600", "57600", "115200", "230400"])
        self.baud.setCurrentText("115200")
        controls.addWidget(self.baud)
        self.connect_button = QPushButton("Connect")
        self.connect_button.clicked.connect(self.toggle_connection)
        controls.addWidget(self.connect_button)
        root.addLayout(controls)

        self.tabs = QTabWidget()
        self.output = QPlainTextEdit()
        self.raw_output = QPlainTextEdit()
        families = QFontDatabase.families()
        font = QFontDatabase.systemFont(QFontDatabase.SystemFont.FixedFont)
        if "Courier New" in families:
            font.setFamily("Courier New")
        for output in (self.output, self.raw_output):
            output.setReadOnly(True)
            output.setMaximumBlockCount(4000)
            output.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
            output.setFont(font)
        self.tabs.addTab(self.output, "KTrace")
        self.tabs.addTab(self.raw_output, "Serial Output")
        root.addWidget(self.tabs, 1)

        prompt = QHBoxLayout()
        prompt.addWidget(QLabel("ktrace>"))
        self.command = QLineEdit()
        self.command.setPlaceholderText("top, list ksema, hist drive, help")
        self.command.returnPressed.connect(self.send_command)
        prompt.addWidget(self.command, 1)
        self.send_button = QPushButton("Send")
        self.send_button.clicked.connect(self.send_command)
        prompt.addWidget(self.send_button)
        root.addLayout(prompt)

        footer = QHBoxLayout()
        self.status = QLabel("Connect to the board, then capture after the run finishes.")
        self.status.setWordWrap(True)
        self.status.setTextFormat(Qt.TextFormat.PlainText)
        footer.addWidget(self.status, 1)
        self.capture_button = QPushButton("Capture Trace")
        self.capture_button.clicked.connect(self.start_capture)
        footer.addWidget(self.capture_button)
        self.save_button = QPushButton("Save Capture…")
        self.save_button.clicked.connect(self.save_capture)
        footer.addWidget(self.save_button)
        root.addLayout(footer)

        for button in self.findChildren(QPushButton):
            button.setAutoDefault(False)

        self.poll_timer = QTimer(self)
        self.poll_timer.setInterval(20)
        self.poll_timer.timeout.connect(self.read_serial)
        # The board can poll RX as slowly as once per 10 ms tick.
        self.tx_bytes = bytearray()
        self.tx_timer = QTimer(self)
        self.tx_timer.setTimerType(Qt.TimerType.PreciseTimer)
        self.tx_timer.setInterval(20)
        self.tx_timer.timeout.connect(self.write_next_byte)
        self.capture_timer = QTimer(self)
        self.capture_timer.setSingleShot(True)
        self.capture_timer.setInterval(5000)
        self.capture_timer.timeout.connect(self.capture_timeout)

        self.refresh_ports()
        self.update_controls()

    def refresh_ports(self):
        if list_ports is None:
            return
        previous = self.port.currentText()
        devices = sorted(list_ports.comports(), key=lambda item: (item.vid is None, item.device))
        self.port.clear()
        self.port.addItems([item.device for item in devices])
        if previous:
            self.port.setCurrentText(previous)

    def update_controls(self):
        connected = self.connection is not None
        busy = self.pending is not None
        available = serial is not None
        self.port.setEnabled(available and not connected)
        self.baud.setEnabled(available and not connected)
        self.refresh_button.setEnabled(available and not connected)
        self.connect_button.setEnabled(available)
        self.connect_button.setText("Disconnect" if connected else "Connect")
        self.command.setEnabled(connected and not busy)
        self.send_button.setEnabled(connected and not busy)
        self.capture_button.setEnabled(available and not busy)
        self.save_button.setEnabled(self.last_capture is not None)
        if not available:
            self.status.setText("Serial access requires pyserial. Install the viewer requirements "
                                "in the Python environment that launched Studio, then restart.")
            self.status.setToolTip(f"Running with {sys.executable}")

    def toggle_connection(self):
        if self.connection is None:
            if self.open_port():
                self.write_command(b"\r")
        else:
            self.disconnect_port()

    def open_port(self) -> bool:
        if serial is None:
            return False
        port = self.port.currentText().strip()
        if not port:
            self.status.setText("Select or enter a serial port.")
            return False
        try:
            self.connection = serial.Serial(port, int(self.baud.currentText()), timeout=0, write_timeout=0.25)
        except (OSError, ValueError) as exc:
            self.status.setText(str(exc))
            return False
        self.serial_output = SerialOutput()
        self.raw_decoder.reset()
        self.reply_decoder.reset()
        self.framed_replies = False
        self.poll_timer.start()
        self.update_controls()
        self.status.setText(f"Connected to {port}")
        self.command.setFocus()
        return True

    def disconnect_port(self, message="Disconnected"):
        self.poll_timer.stop()
        self.tx_timer.stop()
        self.tx_bytes.clear()
        self.capture_timer.stop()
        self.pending = None
        connection, self.connection = self.connection, None
        if connection is not None:
            try:
                connection.close()
            except OSError as exc:
                message = str(exc)
        self.status.setText(message)
        self.update_controls()

    @staticmethod
    def append_output(output: QPlainTextEdit, text: str):
        output.moveCursor(QTextCursor.MoveOperation.End)
        output.insertPlainText(text)
        output.ensureCursorVisible()

    def write_next_byte(self):
        if self.connection is None:
            return
        try:
            if self.connection.write(bytes(self.tx_bytes[:1])) != 1:
                self.disconnect_port("The serial command was only partially sent.")
                return
        except OSError as exc:
            self.disconnect_port(str(exc))
            return
        del self.tx_bytes[0]
        if not self.tx_bytes:
            self.tx_timer.stop()

    def write_command(self, command: bytes) -> bool:
        if self.connection is None:
            return False
        # Older firmware ignores the tag and accepts the plain command.
        self.tx_bytes.extend(COMMAND_TAG + command)
        if not self.tx_timer.isActive():
            self.tx_timer.start()
        if command != b"\r":
            last_line = self.output.document().lastBlock().text()
            prompt = ""
            if last_line != "ktrace> ":
                prompt = "\nktrace> " if last_line else "ktrace> "
            self.append_output(self.output, prompt + command[:-1].decode("utf-8") + "\n")
        return True

    def send_command(self):
        if self.pending is not None:
            return
        command = self.command.text().strip()
        if self.write_command(command.encode("utf-8") + b"\r"):
            self.command.clear()

    def start_capture(self):
        if self.pending is not None:
            return
        if self.connection is None and not self.open_port():
            return
        if self.write_command(b"capture\r"):
            self.pending = bytearray()
            self.status.setText("Reading trace from the board…")
            self.capture_timer.start()
            self.update_controls()

    def capture_timeout(self):
        self.pending = None
        self.status.setText("No complete capture. Check the port and that the trace console is running.")
        self.update_controls()

    def read_serial(self):
        if self.connection is None:
            return
        try:
            chunk = self.connection.read(4096)
        except OSError as exc:
            self.disconnect_port(str(exc))
            return
        if not chunk:
            return
        raw, replies = self.serial_output.feed(chunk)
        if raw:
            self.append_output(self.raw_output, self.raw_decoder.decode(raw).replace("\r", ""))
        if replies:
            self.append_output(self.output, self.reply_decoder.decode(replies).replace("\r", ""))
            if not self.framed_replies and self.pending is not None:
                self.pending.clear()
            self.framed_replies = True

        capture_data = replies if self.framed_replies else raw
        if self.pending is not None and capture_data:
            self.read_capture(capture_data)

    def read_capture(self, data: bytearray):
        self.pending.extend(data)
        start = self.pending.find(CAPTURE_BEGIN)
        if start < 0:
            if CAPTURE_UNSUPPORTED in self.pending:
                self.pending = None
                self.capture_timer.stop()
                self.status.setText("The firmware needs the trace console's capture command.")
                self.update_controls()
            else:
                keep = max(len(CAPTURE_BEGIN), len(CAPTURE_UNSUPPORTED)) - 1
                del self.pending[:-keep]
            return
        self.capture_timer.start()
        end = self.pending.find(CAPTURE_END, start + len(CAPTURE_BEGIN))
        if end >= 0:
            self.last_capture = bytes(self.pending[start:end + len(CAPTURE_END)])
            self.pending = None
            self.capture_timer.stop()
            self.status.setText("Capture loaded in Trace Studio.")
            self.update_controls()
            self.captured.emit(self.last_capture, self.port.currentText().strip())

    def save_capture(self):
        if self.last_capture is None:
            return
        path, _ = QFileDialog.getSaveFileName(self, "Save trace capture", "rk0-capture.log", "Trace log (*.log)")
        if path:
            try:
                Path(path).write_bytes(self.last_capture)
                self.status.setText(f"Saved {path}")
            except OSError as exc:
                self.status.setText(str(exc))

    def done(self, result):
        self.disconnect_port()
        super().done(result)

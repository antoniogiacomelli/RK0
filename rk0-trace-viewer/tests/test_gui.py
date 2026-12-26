"""Desktop interaction checks. Run with QT_QPA_PLATFORM=offscreen on headless hosts."""
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from PySide6.QtCore import QEvent, QPoint, Qt
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QPushButton
from viewer import MainWindow, configure_appearance


class ViewerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])
        configure_appearance(cls.app)

    def setUp(self):
        self.window = MainWindow(ROOT / "examples" / "demo_trace.log")
        self.window.show()
        QApplication.processEvents()

    def tearDown(self):
        self.window.close()
        self.window.deleteLater()
        QApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)

    def test_filters_table_selection_and_inspector(self):
        self.window.kind_filter.setCurrentIndex(2)
        self.assertEqual(self.window.model.rowCount(), 12)
        self.window.table.selectRow(3)
        QApplication.processEvents()
        self.assertEqual(self.window.inspector_title.text(), "PRIORITY")
        self.assertIn("7 → 12", self.window.details.toPlainText())
        self.window.kind_filter.setCurrentIndex(0)
        QTest.keyClicks(self.window.search, "Server free")
        self.assertEqual(self.window.model.rowCount(), 3)
        self.assertTrue(all(e.operation == "FREE" for e in self.window.filtered))

    def test_zoom_and_fit_controls(self):
        timeline = self.window.timeline
        initial = timeline.end - timeline.start
        plus = next(b for b in self.window.findChildren(QPushButton) if b.text() == "+")
        fit = next(b for b in self.window.findChildren(QPushButton) if b.text() == "Fit")
        QTest.mouseClick(plus, Qt.MouseButton.LeftButton)
        self.assertLess(timeline.end - timeline.start, initial)
        QTest.mouseClick(fit, Qt.MouseButton.LeftButton)
        self.assertAlmostEqual(timeline.end - timeline.start, initial)
        self.assertIn("ticks", self.window.range_label.text())

    def test_timeline_click_measure_and_actor_grouping(self):
        timeline = self.window.timeline
        QApplication.processEvents()
        point, event = timeline.points[0]
        QTest.mouseClick(timeline, Qt.MouseButton.LeftButton, pos=point.toPoint())
        self.assertIs(timeline.current, event)
        QTest.mousePress(timeline, Qt.MouseButton.LeftButton, Qt.KeyboardModifier.ShiftModifier, QPoint(300, 90))
        QTest.mouseMove(timeline, QPoint(500, 90))
        QTest.mouseRelease(timeline, Qt.MouseButton.LeftButton, Qt.KeyboardModifier.ShiftModifier, QPoint(500, 90))
        self.assertIsNotNone(timeline.measure)
        self.assertGreater(abs(timeline.measure[1] - timeline.measure[0]), 0)
        self.window.grouping.setCurrentIndex(1)
        self.assertEqual({lane[0] for lane in timeline.lanes}, {"Client", "Server", "Sensor", "Control"})

    def test_frame_file_and_snapshot_tabs(self):
        self.assertEqual(self.window.snapshots.count(), 3)
        QTest.mouseClick(self.window.tabs.tabBar(), Qt.MouseButton.LeftButton,
                         pos=self.window.tabs.tabBar().tabRect(1).center())
        self.assertEqual(self.window.tabs.currentIndex(), 1)
        self.window.open_path(ROOT / "tests" / "reference_frames.rktr")
        self.assertEqual(self.window.model.rowCount(), 3)
        self.assertIn("missing frames", self.window.diagnostics.toPlainText())
        self.assertFalse(self.window.trace.demo)

    def test_missing_serial_dependency_stays_visible_after_reopening(self):
        with patch("serial_console.serial", None), patch("serial_console.list_ports", None):
            self.window.open_serial_console()
            console = self.window.serial_console
            message = console.status.text()
            self.assertIn("requires pyserial", message)
            self.assertIn(sys.executable, console.status.toolTip())
            self.assertFalse(console.connect_button.isEnabled())
            self.assertFalse(console.capture_button.isEnabled())
            console.close()
            self.window.open_serial_console()
            self.assertEqual(console.status.text(), message)

    def test_serial_capture_and_prompt_share_connection(self):
        device = Mock()
        device.write.side_effect = len
        action = next(action for action in self.window.menuBar().actions()[0].menu().actions()
                      if action.text() == "&Capture Trace…")
        capture = (b"KTRACE_CAPTURE_BEGIN\r\nhistory mutex/drive\r\n"
                   b"TICK CYCLE TASK OP RET VAL\r\n42 1 Drive lock 0 0\r\n"
                   b"KTRACE_CAPTURE_END\r\n")

        def frame(reply):
            return b"\x1eKTR" + len(reply).to_bytes(2, "little") + reply

        first = frame(b"\r\n" + capture[:12])
        middle = frame(capture[12:-8])
        last = frame(capture[-8:] + b"ktrace> ")
        top = frame(b"top reply\r\n")
        device.read.side_effect = [
            b"Starting application\r\n" + first[:3],
            first[3:] + b"producer produced 1\r\n" + middle + last[:5],
            last[5:] + b"receiver recvd 1\r\n",
            b"receiver recvd 2\r\n" + top,
        ]

        with patch("serial_console.serial") as backend, patch("serial_console.list_ports", None):
            backend.Serial.return_value = device
            action.trigger()
            console = self.window.serial_console
            console.port.setCurrentText("test-port")
            QTest.mouseClick(console.capture_button, Qt.MouseButton.LeftButton)
            backend.Serial.assert_called_once_with("test-port", 115200, timeout=0, write_timeout=0.25)
            # This test feeds the receive chunks manually.
            console.poll_timer.stop()
            QTest.qWait(250)
            self.assertEqual([call.args[0] for call in device.write.call_args_list],
                             [bytes([byte]) for byte in b"\x1ecapture\r"])
            console.read_serial()
            console.read_serial()
            self.assertIsNone(console.last_capture)
            console.read_serial()
            self.assertEqual(console.last_capture, capture)
            self.assertEqual(self.window.model.rowCount(), 1)
            self.assertEqual(self.window.trace.events[0].subject, "mutex/drive")

            with TemporaryDirectory() as directory:
                path = Path(directory) / "capture.log"
                with patch("serial_console.QFileDialog.getSaveFileName", return_value=(str(path), "")) as dialog:
                    QTest.mouseClick(console.save_button, Qt.MouseButton.LeftButton)
                    self.assertEqual(path.read_bytes(), capture)
                    console.command.setText("top")
                    QTest.keyClick(console.command, Qt.Key.Key_Return)
                    dialog.assert_called_once()
            QTest.qWait(160)
            self.assertEqual([call.args[0] for call in device.write.call_args_list[-5:]],
                             [bytes([byte]) for byte in b"\x1etop\r"])
            console.read_serial()
            self.assertIn("ktrace> top", console.output.toPlainText())
            self.assertIn("top reply", console.output.toPlainText())
            self.assertIn("history mutex/drive", console.output.toPlainText())
            self.assertNotIn("recvd", console.output.toPlainText())
            self.assertNotIn("produced", console.output.toPlainText())
            self.assertNotIn("Starting application", console.output.toPlainText())
            self.assertEqual(console.raw_output.toPlainText(),
                             "Starting application\nproducer produced 1\nreceiver recvd 1\nreceiver recvd 2\n")
            self.assertEqual(console.tabs.tabText(console.tabs.currentIndex()), "KTrace")
            console.close()
            device.close.assert_called_once()

    def test_legacy_serial_capture_remains_available(self):
        device = Mock()
        device.write.side_effect = len
        capture = b"KTRACE_CAPTURE_BEGIN\r\nKTRACE_CAPTURE_END\r\n"
        device.read.return_value = b"application output\r\n" + capture + b"ktrace> "
        with patch("serial_console.serial") as backend, patch("serial_console.list_ports", None):
            backend.Serial.return_value = device
            self.window.open_serial_console()
            console = self.window.serial_console
            console.port.setCurrentText("test-port")
            console.start_capture()
            console.read_serial()
            self.assertEqual(console.last_capture, capture)
            self.assertIn("application output", console.raw_output.toPlainText())
            self.assertEqual(console.output.toPlainText(), "ktrace> capture\n")


if __name__ == "__main__":
    unittest.main()

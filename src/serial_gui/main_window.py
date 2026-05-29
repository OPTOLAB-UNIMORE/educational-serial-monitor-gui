"""
Educational PySide6 example: serial terminal, live plot, and data table.

The application shows a classic Qt/PySide6 structure:
- MainWindow owns the interface and user actions.
- QSerialPort manages the asynchronous serial communication.
- Qt signals/slots update the GUI without blocking the event loop.
"""

import re
from dataclasses import dataclass
from datetime import datetime
from statistics import median

from PySide6.QtCore import QPointF, Qt, QTimer
from PySide6.QtGui import QAction, QColor, QTextCursor
from PySide6.QtSerialPort import QSerialPort, QSerialPortInfo
from PySide6.QtWidgets import (
    QCheckBox,
    QComboBox,
    QDoubleSpinBox,
    QFileDialog,
    QFormLayout,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSizePolicy,
    QSpinBox,
    QStatusBar,
    QTableWidget,
    QTableWidgetItem,
    QTabWidget,
    QTextEdit,
    QVBoxLayout,
    QWidget,
)
from PySide6.QtCharts import QChart, QChartView, QLineSeries, QScatterSeries, QValueAxis

from .metadata import APP_AFFILIATION, APP_AUTHOR, APP_DEPARTMENT, APP_EMAIL, APP_NAME


@dataclass
class DataSample:
    """Single numeric sample extracted from the serial stream."""

    timestamp: str
    value: float
    raw_text: str
    source_time_ms: float | None = None


class MainWindow(QMainWindow):
    """Main application window for the educational serial GUI."""

    MAX_PLOT_POINTS = 200
    MAX_STORED_SAMPLES = 3000
    MAX_TABLE_ROWS = 1000
    MAX_TERMINAL_LINES = 1000

    def __init__(self):
        super().__init__()

        self.serial = QSerialPort(self)
        self.received_buffer = ""
        self.samples: list[DataSample] = []
        self.sample_index = 0
        self.serial_ready = False
        self.pending_table_rows: list[tuple[int, DataSample]] = []
        self.pending_terminal_lines: list[tuple[str, QColor]] = []
        self.plot_dirty = False
        self.analysis_dirty = False
        self.terminal_dirty = False
        self.table_dirty = False

        self.setWindowTitle(f"{APP_NAME} - PySide6")
        self.resize(1050, 720)

        self._create_actions()
        self._create_menu_bar()
        self._create_status_bar()
        self._create_tabs()
        self._connect_signals()
        self._create_update_timers()
        self._apply_y_axis_settings()
        self._set_serial_controls_enabled(False)
        self._refresh_ports()

    def _create_actions(self):
        """Create reusable actions for menus and toolbars."""

        self.refresh_ports_action = QAction("Refresh ports", self)
        self.export_action = QAction("Export TXT", self)
        self.clear_terminal_action = QAction("Clear terminal", self)
        self.clear_data_action = QAction("Clear data", self)
        self.exit_action = QAction("Exit", self)
        self.about_action = QAction("About", self)
        self.instructions_action = QAction("Instructions", self)
        self.sensor_simulator_action = QAction("Firmware: sensor simulator", self)
        self.real_analog_action = QAction("Firmware: real analog read", self)
        self.command_demo_action = QAction("Firmware: command demo", self)
        self.xiao_esp32s3_action = QAction("Firmware: XIAO ESP32S3 A3 read", self)
        self.ads1256_uno_action = QAction("Firmware: Arduino Uno R3 + ADS1256", self)

    def _create_menu_bar(self):
        """Create an example menu bar with both connected and placeholder items."""

        file_menu = self.menuBar().addMenu("&File")
        file_menu.addAction(self.export_action)
        file_menu.addSeparator()
        file_menu.addAction(self.exit_action)

        serial_menu = self.menuBar().addMenu("&Serial")
        serial_menu.addAction(self.refresh_ports_action)
        serial_menu.addAction(self.clear_terminal_action)

        tools_menu = self.menuBar().addMenu("&Tools")
        firmware_menu = tools_menu.addMenu("Arduino firmware examples")
        firmware_menu.addAction(self.sensor_simulator_action)
        firmware_menu.addAction(self.real_analog_action)
        firmware_menu.addAction(self.command_demo_action)
        firmware_menu.addAction(self.xiao_esp32s3_action)
        firmware_menu.addAction(self.ads1256_uno_action)
        tools_menu.addSeparator()
        tools_menu.addAction("Example calibration")
        tools_menu.addAction("Example device settings")

        view_menu = self.menuBar().addMenu("&View")
        view_menu.addAction(self.clear_data_action)

        help_menu = self.menuBar().addMenu("&Help")
        help_menu.addAction(self.instructions_action)
        help_menu.addAction(self.about_action)

    def _create_status_bar(self):
        """Create the bottom status bar."""

        self.connection_label = QLabel("Disconnected")
        status_bar = QStatusBar(self)
        self.setStatusBar(status_bar)
        self.statusBar().showMessage("Ready")
        self.statusBar().addPermanentWidget(self.connection_label)

    def _create_tabs(self):
        """Create all tabs and place them in the central widget."""

        self.tabs = QTabWidget()
        self.tabs.addTab(self._create_terminal_tab(), "Terminal")
        self.tabs.addTab(self._create_plot_tab(), "Live plot")
        self.tabs.addTab(self._create_data_tab(), "Data array")
        self.tabs.addTab(self._create_info_tab(), "Info")
        self.tabs.currentChanged.connect(self._handle_tab_changed)
        self.setCentralWidget(self.tabs)

    def _create_terminal_tab(self):
        """Create the tab used to configure and use the serial terminal."""

        page = QWidget()
        layout = QVBoxLayout(page)

        connection_box = QGroupBox("Serial connection")
        connection_layout = QGridLayout(connection_box)

        self.port_combo = QComboBox()
        self.baud_combo = QComboBox()
        self.baud_combo.addItems(["9600", "19200", "38400", "57600", "115200", "230400"])
        self.baud_combo.setCurrentText("115200")

        self.refresh_button = QPushButton("Refresh")
        self.connect_button = QPushButton("Connect")

        connection_layout.addWidget(QLabel("COM port:"), 0, 0)
        connection_layout.addWidget(self.port_combo, 0, 1)
        connection_layout.addWidget(QLabel("Baud rate:"), 0, 2)
        connection_layout.addWidget(self.baud_combo, 0, 3)
        connection_layout.addWidget(self.refresh_button, 0, 4)
        connection_layout.addWidget(self.connect_button, 0, 5)
        connection_layout.addWidget(QLabel("Available baud values: 9600 - 230400 bit/s"), 1, 1, 1, 3)
        connection_layout.setColumnStretch(1, 1)

        acquisition_box = QGroupBox("Acquisition controls")
        acquisition_layout = QGridLayout(acquisition_box)

        self.start_button = QPushButton("Start")
        self.stop_button = QPushButton("Stop")
        self.status_button = QPushButton("Status")

        self.sample_period_spin = QSpinBox()
        self.sample_period_spin.setRange(10, 10000)
        self.sample_period_spin.setValue(500)
        self.sample_period_spin.setSuffix(" ms")

        self.resolution_combo = QComboBox()
        self.resolution_combo.addItems(["8", "9", "10", "11", "12", "13", "14"])
        self.resolution_combo.setCurrentText("12")

        self.analog_pin_combo = QComboBox()
        self.analog_pin_combo.addItems(["A0", "A1", "A2", "A3", "A4", "A5"])

        self.ads1256_check = QCheckBox("ADS1256 connected")
        self.ads1256_test_read_button = QPushButton("Test read")
        self.ads1256_test_write_button = QPushButton("Test write")
        self.apply_sampling_button = QPushButton("Apply sampling")
        self.apply_resolution_button = QPushButton("Apply resolution")
        self.apply_pin_button = QPushButton("Apply pin")
        self.resolution_label = QLabel("Resolution (8 - 14 bit):")
        self.analog_input_label = QLabel("Analog input (A0 - A5):")

        acquisition_layout.addWidget(self.start_button, 0, 0)
        acquisition_layout.addWidget(self.stop_button, 0, 1)
        acquisition_layout.addWidget(self.status_button, 0, 2)
        acquisition_layout.addWidget(self.ads1256_check, 0, 3)
        acquisition_layout.addWidget(self.ads1256_test_read_button, 0, 4)
        acquisition_layout.addWidget(self.ads1256_test_write_button, 0, 5)
        acquisition_layout.addWidget(QLabel("Sampling time (10 - 10000 ms):"), 1, 0)
        acquisition_layout.addWidget(self.sample_period_spin, 1, 1)
        acquisition_layout.addWidget(self.apply_sampling_button, 1, 2)
        acquisition_layout.addWidget(self.resolution_label, 2, 0)
        acquisition_layout.addWidget(self.resolution_combo, 2, 1)
        acquisition_layout.addWidget(self.apply_resolution_button, 2, 2)
        acquisition_layout.addWidget(self.analog_input_label, 3, 0)
        acquisition_layout.addWidget(self.analog_pin_combo, 3, 1)
        acquisition_layout.addWidget(self.apply_pin_button, 3, 2)
        acquisition_layout.setColumnStretch(3, 1)

        terminal_box = QGroupBox("Serial terminal")
        terminal_layout = QVBoxLayout(terminal_box)

        self.terminal = QTextEdit()
        self.terminal.setReadOnly(True)
        self.terminal.document().setMaximumBlockCount(self.MAX_TERMINAL_LINES)
        self.terminal.setLineWrapMode(QTextEdit.NoWrap)
        self.terminal.setStyleSheet(
            "QTextEdit {"
            "background: #ffffff;"
            "color: #111111;"
            "font-family: Consolas, monospace;"
            "font-size: 10pt;"
            "border: 1px solid #b8b8b8;"
            "}"
        )

        command_layout = QHBoxLayout()
        self.command_edit = QLineEdit()
        self.command_edit.setPlaceholderText("Type a command or a text string to send")
        self.send_button = QPushButton("Send")
        self.line_ending_combo = QComboBox()
        self.line_ending_combo.addItems(["No ending", "LF", "CR", "CR+LF"])
        self.line_ending_combo.setCurrentText("LF")
        self.autoscroll_check = QCheckBox("Autoscroll")
        self.autoscroll_check.setChecked(True)

        command_layout.addWidget(self.command_edit, stretch=1)
        command_layout.addWidget(QLabel("Ending:"))
        command_layout.addWidget(self.line_ending_combo)
        command_layout.addWidget(self.autoscroll_check)
        command_layout.addWidget(self.send_button)

        terminal_layout.addWidget(self.terminal)
        terminal_layout.addLayout(command_layout)

        layout.addWidget(connection_box)
        layout.addWidget(acquisition_box)
        layout.addWidget(terminal_box, stretch=1)
        return page

    def _create_plot_tab(self):
        """Create the tab used to plot numeric samples in real time."""

        page = QWidget()
        layout = QVBoxLayout(page)

        controls = QHBoxLayout()
        self.max_points_spin = QSpinBox()
        self.max_points_spin.setRange(20, self.MAX_STORED_SAMPLES)
        self.max_points_spin.setValue(self.MAX_PLOT_POINTS)
        self.max_points_spin.setSingleStep(20)
        self.max_points_spin.setSuffix(" samples")

        self.auto_y_check = QCheckBox("Auto Y")
        self.auto_y_check.setChecked(True)
        self.remove_dc_check = QCheckBox("Remove DC")
        self.invert_signal_check = QCheckBox("Invert")
        self.peak_detect_check = QCheckBox("Peaks")
        self.peak_detect_check.setChecked(True)
        self.show_points_check = QCheckBox("Markers")
        self.grid_check = QCheckBox("Grid")
        self.grid_check.setChecked(True)

        self.peak_prominence_spin = QDoubleSpinBox()
        self.peak_prominence_spin.setRange(0.0, 1000000.0)
        self.peak_prominence_spin.setDecimals(3)
        self.peak_prominence_spin.setSingleStep(0.01)
        self.peak_prominence_spin.setValue(0.02)
        self.peak_prominence_spin.setSuffix(" V")

        self.peak_distance_spin = QDoubleSpinBox()
        self.peak_distance_spin.setRange(0.1, 5.0)
        self.peak_distance_spin.setDecimals(2)
        self.peak_distance_spin.setSingleStep(0.05)
        self.peak_distance_spin.setValue(0.35)
        self.peak_distance_spin.setSuffix(" s")

        self.y_min_spin = QDoubleSpinBox()
        self.y_min_spin.setRange(-1000000.0, 1000000.0)
        self.y_min_spin.setDecimals(3)
        self.y_min_spin.setSingleStep(0.1)
        self.y_min_spin.setValue(0.0)
        self.y_min_spin.setSuffix(" V")

        self.y_max_spin = QDoubleSpinBox()
        self.y_max_spin.setRange(-1000000.0, 1000000.0)
        self.y_max_spin.setDecimals(3)
        self.y_max_spin.setSingleStep(0.1)
        self.y_max_spin.setValue(3.3)
        self.y_max_spin.setSuffix(" V")

        self.y_tick_spin = QDoubleSpinBox()
        self.y_tick_spin.setRange(0.001, 1000000.0)
        self.y_tick_spin.setDecimals(3)
        self.y_tick_spin.setSingleStep(0.1)
        self.y_tick_spin.setValue(0.1)
        self.y_tick_spin.setSuffix(" V/div")

        self.clear_plot_button = QPushButton("Clear plot")

        controls.addWidget(QLabel("Displayed points:"))
        controls.addWidget(self.max_points_spin)
        controls.addWidget(self.auto_y_check)
        controls.addWidget(self.remove_dc_check)
        controls.addWidget(self.invert_signal_check)
        controls.addWidget(self.peak_detect_check)
        controls.addWidget(QLabel("Y min:"))
        controls.addWidget(self.y_min_spin)
        controls.addWidget(QLabel("Y max:"))
        controls.addWidget(self.y_max_spin)
        controls.addWidget(QLabel("Y step:"))
        controls.addWidget(self.y_tick_spin)
        controls.addWidget(self.show_points_check)
        controls.addWidget(self.grid_check)
        controls.addStretch()
        controls.addWidget(self.clear_plot_button)

        analysis_controls = QHBoxLayout()
        self.peak_count_label = QLabel("Peaks: 0")
        self.frequency_label = QLabel("Main frequency: -- Hz")
        self.bpm_label = QLabel("Rate: -- events/min")
        analysis_controls.addWidget(QLabel("Peak prominence:"))
        analysis_controls.addWidget(self.peak_prominence_spin)
        analysis_controls.addWidget(QLabel("Min distance:"))
        analysis_controls.addWidget(self.peak_distance_spin)
        analysis_controls.addStretch()
        analysis_controls.addWidget(self.peak_count_label)
        analysis_controls.addWidget(self.frequency_label)
        analysis_controls.addWidget(self.bpm_label)

        self.series = QLineSeries()
        self.series.setName("Received numeric value")
        self.peak_series = QScatterSeries()
        self.peak_series.setName("Detected peaks")
        self.peak_series.setMarkerSize(9.0)
        self.peak_series.setColor(QColor("#c62828"))
        self.peak_series.setBorderColor(QColor("#8e0000"))

        self.chart = QChart()
        self.chart.addSeries(self.series)
        self.chart.addSeries(self.peak_series)
        self.chart.setTitle("Real-time data received from serial port")
        self.chart.legend().setVisible(True)

        self.axis_x = QValueAxis()
        self.axis_x.setTitleText("Sample")
        self.axis_x.setLabelFormat("%d")
        self.axis_x.setRange(0, self.MAX_PLOT_POINTS)
        self.axis_x.setGridLineVisible(True)

        self.axis_y = QValueAxis()
        self.axis_y.setTitleText("Value [V]")
        self.axis_y.setLabelFormat("%.2f")
        self.axis_y.setRange(0, 3.3)
        self.axis_y.setGridLineVisible(True)

        self.chart.addAxis(self.axis_x, Qt.AlignBottom)
        self.chart.addAxis(self.axis_y, Qt.AlignLeft)
        self.series.attachAxis(self.axis_x)
        self.series.attachAxis(self.axis_y)
        self.peak_series.attachAxis(self.axis_x)
        self.peak_series.attachAxis(self.axis_y)

        self.chart_view = QChartView(self.chart)
        self.chart_view.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Expanding)

        layout.addLayout(controls)
        layout.addLayout(analysis_controls)
        layout.addWidget(self.chart_view, stretch=1)
        return page

    def _create_data_tab(self):
        """Create the tab used to show received numeric samples as an array."""

        page = QWidget()
        layout = QVBoxLayout(page)

        controls = QHBoxLayout()
        self.export_button = QPushButton("Export TXT")
        self.clear_data_button = QPushButton("Clear data")
        controls.addStretch()
        controls.addWidget(self.export_button)
        controls.addWidget(self.clear_data_button)

        self.table = QTableWidget(0, 4)
        self.table.setHorizontalHeaderLabels(["Index", "Timestamp", "Value", "Raw message"])
        self.table.horizontalHeader().setSectionResizeMode(0, QHeaderView.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(1, QHeaderView.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(2, QHeaderView.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(3, QHeaderView.Stretch)
        self.table.setAlternatingRowColors(True)
        self.table.setEditTriggers(QTableWidget.NoEditTriggers)
        self.table.verticalHeader().setVisible(False)
        self.table.setShowGrid(True)
        self.table.setStyleSheet(
            "QTableWidget {"
            "background: #ffffff;"
            "alternate-background-color: #f3f6f8;"
            "gridline-color: #c6ccd2;"
            "color: #111111;"
            "font-family: Consolas, monospace;"
            "font-size: 10pt;"
            "}"
            "QHeaderView::section {"
            "background: #e6eaf0;"
            "color: #111111;"
            "font-weight: bold;"
            "padding: 5px;"
            "border: 1px solid #c6ccd2;"
            "}"
        )

        layout.addLayout(controls)
        layout.addWidget(self.table, stretch=1)
        return page

    def _create_info_tab(self):
        """Create a simple teaching-oriented information tab."""

        page = QWidget()
        layout = QFormLayout(page)
        layout.addRow("GUI toolkit:", QLabel("PySide6 / Qt Widgets"))
        layout.addRow("Serial backend:", QLabel("QSerialPort asynchronous signals"))
        layout.addRow("Expected data:", QLabel("Text lines containing at least one numeric value"))
        layout.addRow("Example incoming line:", QLabel("DATA t_ms=1234 raw=512 value=2.502 unit=V"))
        layout.addRow("Example outgoing command:", QLabel("SET_PERIOD 500"))
        return page

    def _connect_signals(self):
        """Connect Qt signals to slots."""

        self.refresh_ports_action.triggered.connect(self._refresh_ports)
        self.export_action.triggered.connect(self._export_txt)
        self.clear_terminal_action.triggered.connect(self.terminal.clear)
        self.clear_data_action.triggered.connect(self._clear_data)
        self.exit_action.triggered.connect(self.close)
        self.about_action.triggered.connect(self._show_about)
        self.instructions_action.triggered.connect(self._show_instructions)
        self.sensor_simulator_action.triggered.connect(
            lambda: self._show_firmware_path(
                "Sensor simulator",
                "firmware/arduino_uno_r3_sensor_simulator/arduino_uno_r3_sensor_simulator.ino",
            )
        )
        self.real_analog_action.triggered.connect(
            lambda: self._show_firmware_path(
                "Real analog read",
                "firmware/arduino_real_analog_read/arduino_real_analog_read.ino",
            )
        )
        self.command_demo_action.triggered.connect(
            lambda: self._show_firmware_path(
                "Command demo",
                "firmware/arduino_command_demo/arduino_command_demo.ino",
            )
        )
        self.xiao_esp32s3_action.triggered.connect(
            lambda: self._show_firmware_path(
                "XIAO ESP32S3 A3 read",
                "firmware/xiao_esp32s3_a3_analog_read/xiao_esp32s3_a3_analog_read.ino",
            )
        )
        self.ads1256_uno_action.triggered.connect(
            lambda: self._show_firmware_path(
                "Arduino Uno R3 + ADS1256",
                "firmware/arduino_uno_r3_ads1256/arduino_uno_r3_ads1256.ino",
            )
        )

        self.refresh_button.clicked.connect(self._refresh_ports)
        self.connect_button.clicked.connect(self._toggle_connection)
        self.start_button.clicked.connect(lambda: self._send_protocol_command("START"))
        self.stop_button.clicked.connect(lambda: self._send_protocol_command("STOP"))
        self.status_button.clicked.connect(lambda: self._send_protocol_command("STATUS"))
        self.ads1256_check.toggled.connect(self._handle_ads1256_mode_changed)
        self.ads1256_test_read_button.clicked.connect(lambda: self._send_protocol_command("ADS_TEST_READ"))
        self.ads1256_test_write_button.clicked.connect(lambda: self._send_protocol_command("ADS_TEST_WRITE"))
        self.apply_sampling_button.clicked.connect(self._send_sampling_period)
        self.apply_resolution_button.clicked.connect(self._send_resolution)
        self.apply_pin_button.clicked.connect(self._send_analog_pin)
        self.send_button.clicked.connect(self._send_command)
        self.command_edit.returnPressed.connect(self._send_command)
        self.export_button.clicked.connect(self._export_txt)
        self.clear_data_button.clicked.connect(self._clear_data)
        self.clear_plot_button.clicked.connect(self._clear_plot)
        self.max_points_spin.valueChanged.connect(self._update_plot_window)
        self.auto_y_check.toggled.connect(self._apply_y_axis_settings)
        self.remove_dc_check.toggled.connect(self._rebuild_plot)
        self.invert_signal_check.toggled.connect(self._rebuild_plot)
        self.peak_detect_check.toggled.connect(self._mark_analysis_dirty)
        self.peak_prominence_spin.valueChanged.connect(self._mark_analysis_dirty)
        self.peak_distance_spin.valueChanged.connect(self._mark_analysis_dirty)
        self.y_min_spin.valueChanged.connect(self._apply_y_axis_settings)
        self.y_max_spin.valueChanged.connect(self._apply_y_axis_settings)
        self.y_tick_spin.valueChanged.connect(self._apply_y_axis_settings)
        self.show_points_check.toggled.connect(self.series.setPointsVisible)
        self.grid_check.toggled.connect(self._set_grid_visible)

        self.serial.readyRead.connect(self._read_serial_data)
        self.serial.errorOccurred.connect(self._handle_serial_error)

    def _create_update_timers(self):
        """Create throttled GUI refresh timers for high-rate serial streams."""

        self.plot_update_timer = QTimer(self)
        self.plot_update_timer.setInterval(33)
        self.plot_update_timer.timeout.connect(self._refresh_plot_if_needed)
        self.plot_update_timer.start()

        self.analysis_update_timer = QTimer(self)
        self.analysis_update_timer.setInterval(500)
        self.analysis_update_timer.timeout.connect(self._refresh_analysis_if_needed)
        self.analysis_update_timer.start()

        self.table_update_timer = QTimer(self)
        self.table_update_timer.setInterval(250)
        self.table_update_timer.timeout.connect(self._flush_pending_table_rows)
        self.table_update_timer.start()

        self.terminal_update_timer = QTimer(self)
        self.terminal_update_timer.setInterval(250)
        self.terminal_update_timer.timeout.connect(self._flush_pending_terminal_lines)
        self.terminal_update_timer.start()

    def _refresh_ports(self):
        """Scan available serial ports and show them in the COM selector."""

        current_port = self.port_combo.currentData()
        self.port_combo.clear()

        for port_info in QSerialPortInfo.availablePorts():
            label = f"{port_info.portName()} - {port_info.description()}"
            self.port_combo.addItem(label, port_info.portName())

        if self.port_combo.count() == 0:
            self.port_combo.addItem("No serial ports found", None)
            self.connect_button.setEnabled(False)
        else:
            self.connect_button.setEnabled(True)
            index = self.port_combo.findData(current_port)
            if index >= 0:
                self.port_combo.setCurrentIndex(index)

        self.statusBar().showMessage("Serial ports refreshed", 2500)

    def _toggle_connection(self):
        """Open or close the selected serial port."""

        if self.serial.isOpen():
            self._close_serial_port()
            self.connect_button.setText("Connect")
            self._append_terminal("Disconnected from serial port", QColor("#666666"))
            return

        port_name = self.port_combo.currentData()
        if not port_name:
            QMessageBox.warning(self, "Serial port", "No serial port is available.")
            return

        self._close_serial_port()
        self.serial.setPortName(port_name)
        self.serial.setBaudRate(int(self.baud_combo.currentText()))
        self.serial.setDataBits(QSerialPort.DataBits.Data8)
        self.serial.setParity(QSerialPort.Parity.NoParity)
        self.serial.setStopBits(QSerialPort.StopBits.OneStop)
        self.serial.setFlowControl(QSerialPort.FlowControl.NoFlowControl)

        if self.serial.open(QSerialPort.OpenModeFlag.ReadWrite):
            self.serial.clearError()
            self.serial_ready = False
            self.received_buffer = ""
            self._set_serial_controls_enabled(False)
            self.connect_button.setText("Disconnect")
            self.connection_label.setText(f"Connected: {port_name} - starting")
            self._append_terminal(
                f"Connected to {port_name}. Waiting for Arduino reset...",
                QColor("#2f7d32"),
            )
            QTimer.singleShot(2000, self._finish_serial_startup)
        else:
            self._close_serial_port()
            QMessageBox.critical(self, "Connection error", self.serial.errorString())

    def _close_serial_port(self):
        """Close the serial port and reset serial state before a new open attempt."""

        if self.serial.isOpen():
            self.serial.close()
        self.serial.clearError()
        self.serial_ready = False
        self._set_serial_controls_enabled(False)
        self.connection_label.setText("Disconnected")

    def _finish_serial_startup(self):
        """Enable serial commands after the board reset window has elapsed."""

        if not self.serial.isOpen():
            return

        self.serial.clearError()
        self.serial_ready = True
        self._set_serial_controls_enabled(True)
        self.connection_label.setText(f"Connected: {self.serial.portName()} - ready")
        self._append_terminal("Device ready. Commands are now enabled.", QColor("#2f7d32"))

    def _set_serial_controls_enabled(self, enabled):
        """Enable or disable widgets that send serial commands."""

        for widget in (
            self.start_button,
            self.stop_button,
            self.status_button,
            self.apply_sampling_button,
            self.apply_resolution_button,
            self.apply_pin_button,
            self.ads1256_test_read_button,
            self.ads1256_test_write_button,
            self.command_edit,
            self.send_button,
        ):
            widget.setEnabled(enabled)

        self.ads1256_test_read_button.setEnabled(enabled and self.ads1256_check.isChecked())
        self.ads1256_test_write_button.setEnabled(enabled and self.ads1256_check.isChecked())

    def _send_command(self):
        """Send a text command to the serial device."""

        text = self.command_edit.text()
        if not text:
            return

        if self._send_protocol_command(text):
            self.command_edit.clear()

    def _send_protocol_command(self, text):
        """Send a protocol command or free text string to the serial device."""

        if not self.serial.isOpen():
            QMessageBox.warning(self, "Serial port", "Connect to a serial port before sending data.")
            return False

        if not self.serial_ready:
            self._append_terminal("Command ignored: serial device is still starting.", QColor("#c62828"))
            self.statusBar().showMessage("Wait until the serial device is ready", 2500)
            return False

        payload = text + self._selected_line_ending()
        bytes_written = self.serial.write(payload.encode("utf-8"))
        if bytes_written == -1:
            self._append_terminal(f"TX error: {self.serial.errorString()}", QColor("#c62828"))
            return False

        self._append_terminal(f"TX {self._now()} | {text}", QColor("#1565c0"))
        return True

    def _send_sampling_period(self):
        """Send the sampling period selected in the GUI."""

        self._send_protocol_command(f"SET_PERIOD {self.sample_period_spin.value()}")

    def _send_resolution(self):
        """Send the ADC resolution selected in the GUI."""

        self._send_protocol_command(f"SET_RESOLUTION {self.resolution_combo.currentText()}")

    def _send_analog_pin(self):
        """Send the selected analog pin as a zero-based Arduino index."""

        pin_index = self.analog_pin_combo.currentIndex()
        self._send_protocol_command(f"SET_PIN {pin_index}")

    def _handle_ads1256_mode_changed(self, enabled):
        """Switch GUI choices between built-in Arduino ADC inputs and ADS1256 inputs."""

        current_resolution = self.resolution_combo.currentText()
        self.resolution_combo.clear()
        if enabled:
            self.resolution_combo.addItems([str(bits) for bits in range(8, 25)])
            self.resolution_combo.setCurrentText("24")
            self.resolution_label.setText("Resolution (8 - 24 bit):")
            self.analog_pin_combo.clear()
            self.analog_pin_combo.addItems([f"ADS{i}" for i in range(1, 9)])
            self.analog_input_label.setText("ADS1256 input (1 - 8):")
            self.statusBar().showMessage("ADS1256 mode enabled", 2500)
        else:
            self.resolution_combo.addItems(["8", "9", "10", "11", "12", "13", "14"])
            if self.resolution_combo.findText(current_resolution) >= 0:
                self.resolution_combo.setCurrentText(current_resolution)
            else:
                self.resolution_combo.setCurrentText("12")
            self.resolution_label.setText("Resolution (8 - 14 bit):")
            self.analog_pin_combo.clear()
            self.analog_pin_combo.addItems(["A0", "A1", "A2", "A3", "A4", "A5"])
            self.analog_input_label.setText("Analog input (A0 - A5):")
            self.statusBar().showMessage("Arduino ADC mode enabled", 2500)

        serial_enabled = self.serial.isOpen() and self.serial_ready
        self.ads1256_test_read_button.setEnabled(serial_enabled and enabled)
        self.ads1256_test_write_button.setEnabled(serial_enabled and enabled)

    def _selected_line_ending(self):
        """Convert the selected line ending label to real control characters."""

        endings = {
            "No ending": "",
            "LF": "\n",
            "CR": "\r",
            "CR+LF": "\r\n",
        }
        return endings[self.line_ending_combo.currentText()]

    def _read_serial_data(self):
        """Read available serial bytes and process complete text lines."""

        raw_bytes = self.serial.readAll().data()
        text = raw_bytes.decode("utf-8", errors="replace")
        text = text.replace("\r\n", "\n").replace("\r", "\n")
        self.received_buffer += text

        while "\n" in self.received_buffer:
            line, self.received_buffer = self.received_buffer.split("\n", 1)
            self._process_received_line(line.strip())

    def _process_received_line(self, line):
        """Display a complete received line and extract a numeric value if present."""

        if not line:
            return

        timestamp = self._now()
        if not line.upper().startswith("DATA"):
            self._queue_terminal_line(f"RX {timestamp} | {line}", QColor("#00695c"))
        elif self.tabs.currentWidget() is not None and self.tabs.tabText(self.tabs.currentIndex()) == "Terminal":
            self._queue_terminal_line(f"RX {timestamp} | {line}", QColor("#00695c"))

        if not line.upper().startswith("DATA"):
            return

        value = self._extract_first_float(line)
        if value is None:
            return

        sample = DataSample(
            timestamp=timestamp,
            value=value,
            raw_text=line,
            source_time_ms=self._extract_named_float(line, "t_ms"),
        )
        self.samples.append(sample)
        self.sample_index += 1
        self._trim_stored_samples()
        self.pending_table_rows.append((self.sample_index, sample))
        self.table_dirty = True
        self.plot_dirty = True
        self.analysis_dirty = True

    def _trim_stored_samples(self):
        """Keep only the most recent samples in memory for live visualization."""

        excess_samples = len(self.samples) - self.MAX_STORED_SAMPLES
        if excess_samples > 0:
            del self.samples[:excess_samples]

    def _extract_first_float(self, text):
        """Extract the numeric sample value from a received text line."""

        value_match = re.search(r"\bvalue\s*=\s*([-+]?\d+(?:[.,]\d+)?(?:[eE][-+]?\d+)?)", text)
        if value_match is not None:
            return float(value_match.group(1).replace(",", "."))

        match = re.search(r"[-+]?\d+(?:[.,]\d+)?(?:[eE][-+]?\d+)?", text)
        if match is None:
            return None
        return float(match.group(0).replace(",", "."))

    def _extract_named_float(self, text, field_name):
        """Extract one named numeric field from a received text line."""

        match = re.search(rf"\b{re.escape(field_name)}\s*=\s*([-+]?\d+(?:[.,]\d+)?(?:[eE][-+]?\d+)?)", text)
        if match is None:
            return None
        return float(match.group(1).replace(",", "."))

    def _append_terminal(self, text, color):
        """Append colored text to the terminal area."""

        self.terminal.setTextColor(color)
        self.terminal.append(text)

        if self.autoscroll_check.isChecked():
            self.terminal.moveCursor(QTextCursor.End)

    def _queue_terminal_line(self, text, color):
        """Queue a terminal line so high-rate data does not block serial handling."""

        self.pending_terminal_lines.append((text, color))
        self.terminal_dirty = True

    def _flush_pending_terminal_lines(self):
        """Append a bounded number of terminal lines to keep the UI responsive."""

        if not self.terminal_dirty:
            return

        max_lines_per_flush = 80
        lines = self.pending_terminal_lines[:max_lines_per_flush]
        del self.pending_terminal_lines[:max_lines_per_flush]

        for text, color in lines:
            self._append_terminal(text, color)

        if not self.pending_terminal_lines:
            self.terminal_dirty = False

    def _flush_pending_table_rows(self):
        """Append pending sample rows in batches instead of per serial line."""

        if not self.table_dirty:
            return
        if self.tabs.tabText(self.tabs.currentIndex()) != "Data array":
            self.pending_table_rows.clear()
            self.table_dirty = False
            return

        max_rows_per_flush = 200
        rows = self.pending_table_rows[:max_rows_per_flush]
        del self.pending_table_rows[:max_rows_per_flush]

        if rows:
            self.table.setUpdatesEnabled(False)
            for index, sample in rows:
                self._add_sample_to_table(index, sample)
            excess_rows = self.table.rowCount() - self.MAX_TABLE_ROWS
            for _ in range(max(0, excess_rows)):
                self.table.removeRow(0)
            self.table.setUpdatesEnabled(True)
            self.table.scrollToBottom()

        if not self.pending_table_rows:
            self.table_dirty = False

    def _handle_tab_changed(self, _index):
        """Refresh tab-specific views only when they are visible."""

        current_tab = self.tabs.tabText(self.tabs.currentIndex())
        if current_tab == "Data array":
            self._rebuild_table_from_recent_samples()
        elif current_tab == "Live plot":
            self.plot_dirty = True
            self.analysis_dirty = True

    def _rebuild_table_from_recent_samples(self):
        """Show only the most recent stored samples in the table."""

        self.pending_table_rows.clear()
        self.table_dirty = False
        first_index = self.sample_index - len(self.samples) + 1
        recent_samples = self.samples[-self.MAX_TABLE_ROWS:]
        recent_first_index = first_index + len(self.samples) - len(recent_samples)

        self.table.setUpdatesEnabled(False)
        self.table.setRowCount(0)
        for offset, sample in enumerate(recent_samples):
            index = max(1, recent_first_index + offset)
            self._add_sample_to_table(index, sample)
        self.table.setUpdatesEnabled(True)
        self.table.scrollToBottom()

    def _add_sample_to_table(self, index, sample):
        """Append one sample to the table widget."""

        row = self.table.rowCount()
        self.table.insertRow(row)
        self.table.setItem(row, 0, QTableWidgetItem(str(index)))
        self.table.setItem(row, 1, QTableWidgetItem(sample.timestamp))
        self.table.setItem(row, 2, QTableWidgetItem(f"{sample.value:.6g}"))
        self.table.setItem(row, 3, QTableWidgetItem(sample.raw_text))

    def _add_sample_to_plot(self, index, value):
        """Append one sample to the live chart and update axes."""

        self.series.append(QPointF(index, self._process_plot_value(value)))
        max_points = self.max_points_spin.value()

        if self.series.count() > max_points:
            self.series.removePoints(0, self.series.count() - max_points)
            self.analysis_dirty = True

        first_x = max(0, index - max_points)
        self.axis_x.setRange(first_x, max(index, max_points))

        if self.remove_dc_check.isChecked():
            self._rebuild_plot()
            return

        self._apply_y_axis_settings()
        self.analysis_dirty = True

    def _refresh_plot_if_needed(self):
        """Refresh the chart at a fixed rate even if samples arrive faster."""

        if not self.plot_dirty:
            return

        self.plot_dirty = False
        self._rebuild_plot()

    def _update_plot_window(self):
        """Apply the selected number of visible points to the current plot."""

        self._rebuild_plot()

        if self.sample_index > 0:
            first_x = max(0, self.sample_index - self.max_points_spin.value())
            self.axis_x.setRange(first_x, self.sample_index)

    def _rebuild_plot(self):
        """Rebuild plotted points after display-only processing settings change."""

        self.series.clear()
        max_points = self.max_points_spin.value()
        visible_samples = self.samples[-max_points:]
        first_index = self.sample_index - len(visible_samples) + 1

        if not visible_samples:
            self.axis_x.setRange(0, max_points)
            self.series.clear()
            self._apply_y_axis_settings()
            self.analysis_dirty = True
            return

        dc_offset = 0.0
        if self.remove_dc_check.isChecked():
            dc_offset = sum(sample.value for sample in visible_samples) / len(visible_samples)

        points = []
        for offset, sample in enumerate(visible_samples):
            value = self._process_plot_value(sample.value, dc_offset)
            points.append(QPointF(first_index + offset, value))

        self.series.replace(points)

        self.axis_x.setRange(max(0, first_index), max(self.sample_index, max_points))
        self._apply_y_axis_settings()
        self.analysis_dirty = True

    def _process_plot_value(self, value, dc_offset=0.0):
        """Apply display-only signal processing before plotting."""

        processed_value = value - dc_offset
        if self.invert_signal_check.isChecked():
            processed_value = -processed_value
        return processed_value

    def _visible_processed_points(self):
        """Return visible plot points as tuples with sample index, time in seconds, and value."""

        max_points = self.max_points_spin.value()
        visible_samples = self.samples[-max_points:]
        first_index = self.sample_index - len(visible_samples) + 1
        if not visible_samples:
            return []

        dc_offset = 0.0
        if self.remove_dc_check.isChecked():
            dc_offset = sum(sample.value for sample in visible_samples) / len(visible_samples)

        first_source_time_ms = visible_samples[0].source_time_ms
        points = []
        for offset, sample in enumerate(visible_samples):
            index = first_index + offset
            if first_source_time_ms is not None and sample.source_time_ms is not None:
                time_s = (sample.source_time_ms - first_source_time_ms) / 1000.0
            else:
                time_s = offset * self.sample_period_spin.value() / 1000.0
            points.append((index, time_s, self._process_plot_value(sample.value, dc_offset)))
        return points

    def _update_peak_analysis(self):
        """Detect visible signal peaks and estimate the main frequency from peak spacing."""

        self.peak_series.clear()
        if not self.peak_detect_check.isChecked():
            self.peak_count_label.setText("Peaks: 0")
            self.frequency_label.setText("Main frequency: -- Hz")
            self.bpm_label.setText("Rate: -- events/min")
            return

        points = self._visible_processed_points()
        peaks = self._detect_peaks(points)

        self.peak_series.replace([QPointF(index, value) for index, _time_s, value in peaks])

        self.peak_count_label.setText(f"Peaks: {len(peaks)}")
        if len(peaks) < 2:
            self.frequency_label.setText("Main frequency: -- Hz")
            self.bpm_label.setText("Rate: -- events/min")
            return

        intervals = [
            peaks[i][1] - peaks[i - 1][1]
            for i in range(1, len(peaks))
            if peaks[i][1] > peaks[i - 1][1]
        ]
        if not intervals:
            self.frequency_label.setText("Main frequency: -- Hz")
            self.bpm_label.setText("Rate: -- events/min")
            return

        frequency_hz = 1.0 / median(intervals)
        self.frequency_label.setText(f"Main frequency: {frequency_hz:.3f} Hz")
        self.bpm_label.setText(f"Rate: {frequency_hz * 60.0:.1f} events/min")

    def _detect_peaks(self, points):
        """Detect generic signal peaks using smoothing, prominence, and minimum spacing."""

        if len(points) < 3:
            return []

        smoothed_points = self._smooth_points(points)
        values = [point[2] for point in smoothed_points]
        sorted_values = sorted(values)
        signal_range = sorted_values[-1] - sorted_values[0]
        robust_range = sorted_values[int(0.9 * (len(sorted_values) - 1))] - sorted_values[int(0.1 * (len(sorted_values) - 1))]

        if signal_range <= 0:
            return []

        baseline = median(values)
        min_prominence = max(self.peak_prominence_spin.value(), robust_range * 0.20)
        min_distance_s = self.peak_distance_spin.value()
        valley_window_s = max(min_distance_s * 0.75, 0.25)
        candidates = []

        for i in range(1, len(smoothed_points) - 1):
            previous_value = smoothed_points[i - 1][2]
            index, time_s, value = smoothed_points[i]
            next_value = smoothed_points[i + 1][2]

            if not (value > previous_value and value >= next_value):
                continue
            if value < baseline:
                continue

            left_values = [
                smoothed_points[j][2]
                for j in range(i - 1, -1, -1)
                if time_s - smoothed_points[j][1] <= valley_window_s
            ]
            right_values = [
                smoothed_points[j][2]
                for j in range(i + 1, len(smoothed_points))
                if smoothed_points[j][1] - time_s <= valley_window_s
            ]
            if not left_values or not right_values:
                continue

            local_prominence = value - max(min(left_values), min(right_values))
            if local_prominence >= min_prominence:
                original_value = points[i][2]
                candidates.append((index, time_s, original_value, value))

        peaks = []
        for candidate in candidates:
            if not peaks or candidate[1] - peaks[-1][1] >= min_distance_s:
                peaks.append(candidate)
            elif candidate[3] > peaks[-1][3]:
                peaks[-1] = candidate
        return [(index, time_s, original_value) for index, time_s, original_value, _smoothed_value in peaks]

    def _smooth_points(self, points):
        """Apply a short moving average to reduce noise before peak detection."""

        if len(points) < 5:
            return points

        intervals = [
            points[i][1] - points[i - 1][1]
            for i in range(1, len(points))
            if points[i][1] > points[i - 1][1]
        ]
        if not intervals:
            return points

        sample_interval_s = median(intervals)
        if sample_interval_s <= 0:
            return points

        window_size = int(round(0.12 / sample_interval_s))
        window_size = max(3, min(window_size, 11))
        if window_size % 2 == 0:
            window_size += 1

        radius = window_size // 2
        smoothed_points = []
        for i, (index, time_s, _value) in enumerate(points):
            start = max(0, i - radius)
            stop = min(len(points), i + radius + 1)
            average = sum(points[j][2] for j in range(start, stop)) / (stop - start)
            smoothed_points.append((index, time_s, average))
        return smoothed_points

    def _mark_analysis_dirty(self):
        """Schedule peak analysis on the next analysis timer tick."""

        self.analysis_dirty = True

    def _refresh_analysis_if_needed(self):
        """Refresh peak analysis at a lower rate than the plot."""

        if not self.analysis_dirty:
            return

        self.analysis_dirty = False
        self._update_peak_analysis()

    def _apply_y_axis_settings(self):
        """Apply automatic or manual Y axis limits."""

        self.y_min_spin.setEnabled(not self.auto_y_check.isChecked())
        self.y_max_spin.setEnabled(not self.auto_y_check.isChecked())
        self.y_tick_spin.setEnabled(not self.auto_y_check.isChecked())

        if not self.auto_y_check.isChecked():
            minimum = self.y_min_spin.value()
            maximum = self.y_max_spin.value()
            if minimum >= maximum:
                return
            self.axis_y.setRange(minimum, maximum)
            self._apply_y_tick_interval()
            return

        values = [point.y() for point in self.series.points()]
        if not values:
            self.axis_y.setRange(0, 3.3)
            return

        minimum = min(values)
        maximum = max(values)
        padding = max((maximum - minimum) * 0.1, 0.05)
        self.axis_y.setRange(minimum - padding, maximum + padding)

    def _apply_y_tick_interval(self):
        """Apply the manual Y grid interval, including sub-volt divisions."""

        tick_interval = self.y_tick_spin.value()
        self.axis_y.setTickType(QValueAxis.TickType.TicksDynamic)
        self.axis_y.setTickAnchor(0.0)
        self.axis_y.setTickInterval(tick_interval)

    def _set_grid_visible(self, visible):
        """Show or hide chart grid lines."""

        self.axis_x.setGridLineVisible(visible)
        self.axis_y.setGridLineVisible(visible)

    def _clear_plot(self):
        """Clear only the plotted line."""

        self.series.clear()
        self.peak_series.clear()
        self.axis_x.setRange(0, self.max_points_spin.value())
        self._apply_y_axis_settings()
        self.peak_count_label.setText("Peaks: 0")
        self.frequency_label.setText("Main frequency: -- Hz")
        self.bpm_label.setText("Rate: -- events/min")

    def _clear_data(self):
        """Clear received samples, table rows, and plot data."""

        self.samples.clear()
        self.sample_index = 0
        self.pending_table_rows.clear()
        self.pending_terminal_lines.clear()
        self.plot_dirty = False
        self.analysis_dirty = False
        self.table_dirty = False
        self.terminal_dirty = False
        self.table.setRowCount(0)
        self._clear_plot()
        self.statusBar().showMessage("Data cleared", 2500)

    def _export_txt(self):
        """Export the received numeric samples to a text file."""

        if not self.samples:
            QMessageBox.information(self, "Export TXT", "There are no samples to export.")
            return

        path, _ = QFileDialog.getSaveFileName(
            self,
            "Export samples as TXT",
            "serial_samples.txt",
            "Text files (*.txt);;All files (*.*)",
        )
        if not path:
            return

        with open(path, "w", encoding="utf-8") as file:
            file.write("index\ttimestamp\tvalue\traw_message\n")
            for index, sample in enumerate(self.samples, start=1):
                file.write(f"{index}\t{sample.timestamp}\t{sample.value}\t{sample.raw_text}\n")

        self.statusBar().showMessage(f"Exported {len(self.samples)} samples", 3000)

    def _handle_serial_error(self, error):
        """Report relevant serial errors without disturbing normal close events."""

        ignored_errors = {
            QSerialPort.SerialPortError.NoError,
            QSerialPort.SerialPortError.TimeoutError,
        }
        if error in ignored_errors:
            return

        self._append_terminal(f"Serial error: {self.serial.errorString()}", QColor("#c62828"))

    def _show_about(self):
        """Show a short description of the example application."""

        QMessageBox.about(
            self,
            "About",
            f"{APP_NAME}\n"
            f"Author: {APP_AUTHOR}\n"
            f"{APP_DEPARTMENT}\n"
            f"{APP_AFFILIATION}\n"
            f"{APP_EMAIL}\n\n"
            "Educational PySide6 GUI example.\n"
            "Features: menu bar, tabs, serial terminal, real-time plot, data table, and TXT export.",
        )

    def _show_instructions(self):
        """Show short user instructions for the educational workflow."""

        QMessageBox.information(
            self,
            "Instructions",
            "1. Load one Arduino firmware example from the Tools menu.\n"
            "2. Select the COM port and baud rate, then press Connect.\n"
            "3. Use Start and Stop to control data transmission.\n"
            "4. Set sampling time, ADC resolution, and analog input from the Terminal tab.\n"
            "5. Open Live plot to tune graph settings.\n"
            "6. Open Data array to inspect and export received samples.",
        )

    def _show_firmware_path(self, title, relative_path):
        """Show the path of an example Arduino firmware file."""

        QMessageBox.information(
            self,
            title,
            "Open this sketch with Arduino IDE:\n\n"
            f"{relative_path}\n\n"
            "After uploading it to the board, connect from the Terminal tab.",
        )

    @staticmethod
    def _now():
        """Return a timestamp suitable for terminal and table messages."""

        return datetime.now().strftime("%H:%M:%S.%f")[:-3]

    def closeEvent(self, event):
        """Close the serial port before the application exits."""

        self._close_serial_port()
        event.accept()

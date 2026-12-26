/*
 * Odev5_ADC - MainForm.cs
 *
 * Shows the internal temperature sensor measurements sent by the Tiva C
 * LaunchPad (EK-TM4C123GXL) over the ICDI virtual COM port
 * (UART0, 115200 8N1, no handshake).
 *
 * Board -> PC (once per second while streaming):
 *     ADC:1850,TEMP:32.5
 * PC -> Board commands:  START, STOP, READ, RAW
 * Board replies:         OK START, OK STOP, <measurement>, RAW:x,AVG:y, ERR ...
 *
 * Only values received from the board are displayed; nothing is simulated.
 * The user interface is built in code (no *.Designer.cs file).
 */
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Text;
using System.Windows.Forms;

namespace Odev5_ADC
{
	public class MainForm : Form
	{
		private const int BaudRate = 115200;
		private const int MaxLogLength = 60000;
		private const int MaxRxLineLength = 256;
		private const int ChartPoints = 60;
		private const int StaleSeconds = 3;

		// Controls
		private ComboBox comboPorts;
		private Button buttonRefresh;
		private Button buttonConnect;
		private Label labelStatus;
		private Label labelAdcValue;
		private Label labelTempValue;
		private Label labelLastTime;
		private Label labelCounters;
		private Label labelDataAge;
		private Button buttonStart;
		private Button buttonStop;
		private Button buttonReadOnce;
		private Button buttonReadRaw;
		private TemperatureChart chart;
		private TextBox textLog;
		private Button buttonClearLog;
		private Timer uiTimer;

		// Serial state ('port' is only used on the UI thread).
		private SerialPort port;
		private readonly StringBuilder rxLine = new StringBuilder();

		// Measurement state
		private bool haveMeasurement;
		private DateTime lastMeasurementTime;
		private int measurementCount;
		private int malformedCount;

		public MainForm()
		{
			BuildUi();
			RefreshPortList();
			UpdateConnectionUi();
			ShowNoData();
			Log("Program started. Select the 'Stellaris Virtual Serial Port' COM port and press Connect.");
		}

		// ------------------------------------------------------------------
		// User interface construction
		// ------------------------------------------------------------------
		private void BuildUi()
		{
			SuspendLayout();

			Text = "Odev5 ADC - Tiva C Internal Temperature Sensor";
			ClientSize = new Size(820, 720);
			MinimumSize = new Size(836, 660);
			StartPosition = FormStartPosition.CenterScreen;
			Font = new Font("Segoe UI", 9F);

			// --- Connection --------------------------------------------------
			GroupBox groupConnection = new GroupBox();
			groupConnection.Text = "Connection (115200, 8N1, no handshake)";
			groupConnection.Location = new Point(12, 8);
			groupConnection.Size = new Size(796, 58);
			groupConnection.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			Label labelPort = new Label();
			labelPort.Text = "COM port:";
			labelPort.Location = new Point(12, 26);
			labelPort.AutoSize = true;

			comboPorts = new ComboBox();
			comboPorts.DropDownStyle = ComboBoxStyle.DropDownList;
			comboPorts.Location = new Point(80, 22);
			comboPorts.Size = new Size(110, 23);

			buttonRefresh = new Button();
			buttonRefresh.Text = "Refresh";
			buttonRefresh.Location = new Point(198, 21);
			buttonRefresh.Size = new Size(85, 26);
			buttonRefresh.Click += new EventHandler(ButtonRefresh_Click);

			buttonConnect = new Button();
			buttonConnect.Text = "Connect";
			buttonConnect.Location = new Point(291, 21);
			buttonConnect.Size = new Size(95, 26);
			buttonConnect.Click += new EventHandler(ButtonConnect_Click);

			labelStatus = new Label();
			labelStatus.Location = new Point(400, 26);
			labelStatus.Size = new Size(385, 20);
			labelStatus.Font = new Font("Segoe UI", 9F, FontStyle.Bold);
			labelStatus.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			groupConnection.Controls.Add(labelPort);
			groupConnection.Controls.Add(comboPorts);
			groupConnection.Controls.Add(buttonRefresh);
			groupConnection.Controls.Add(buttonConnect);
			groupConnection.Controls.Add(labelStatus);

			// --- Live values -------------------------------------------------
			GroupBox groupValues = new GroupBox();
			groupValues.Text = "Live measurement (from the board)";
			groupValues.Location = new Point(12, 72);
			groupValues.Size = new Size(520, 160);

			Label captionAdc = new Label();
			captionAdc.Text = "ADC value (12-bit, average of 8, 0-4095)";
			captionAdc.Location = new Point(12, 22);
			captionAdc.Size = new Size(240, 18);

			labelAdcValue = new Label();
			labelAdcValue.Location = new Point(8, 40);
			labelAdcValue.Size = new Size(240, 56);
			labelAdcValue.Font = new Font("Segoe UI", 32F, FontStyle.Bold);
			labelAdcValue.TextAlign = ContentAlignment.MiddleLeft;

			Label captionTemp = new Label();
			captionTemp.Text = "Die temperature (°C)";
			captionTemp.Location = new Point(264, 22);
			captionTemp.Size = new Size(240, 18);

			labelTempValue = new Label();
			labelTempValue.Location = new Point(260, 40);
			labelTempValue.Size = new Size(250, 56);
			labelTempValue.Font = new Font("Segoe UI", 32F, FontStyle.Bold);
			labelTempValue.TextAlign = ContentAlignment.MiddleLeft;

			labelLastTime = new Label();
			labelLastTime.Location = new Point(12, 104);
			labelLastTime.Size = new Size(500, 18);

			labelCounters = new Label();
			labelCounters.Location = new Point(12, 126);
			labelCounters.Size = new Size(500, 18);
			labelCounters.ForeColor = Color.DimGray;

			groupValues.Controls.Add(captionAdc);
			groupValues.Controls.Add(labelAdcValue);
			groupValues.Controls.Add(captionTemp);
			groupValues.Controls.Add(labelTempValue);
			groupValues.Controls.Add(labelLastTime);
			groupValues.Controls.Add(labelCounters);

			// --- Commands ----------------------------------------------------
			GroupBox groupCommands = new GroupBox();
			groupCommands.Text = "Board commands";
			groupCommands.Location = new Point(540, 72);
			groupCommands.Size = new Size(268, 160);
			groupCommands.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			buttonStart = new Button();
			buttonStart.Text = "Start Streaming";
			buttonStart.Location = new Point(12, 22);
			buttonStart.Size = new Size(120, 30);
			buttonStart.Click += new EventHandler(ButtonStart_Click);

			buttonStop = new Button();
			buttonStop.Text = "Stop Streaming";
			buttonStop.Location = new Point(138, 22);
			buttonStop.Size = new Size(120, 30);
			buttonStop.Click += new EventHandler(ButtonStop_Click);

			buttonReadOnce = new Button();
			buttonReadOnce.Text = "Read Once";
			buttonReadOnce.Location = new Point(12, 58);
			buttonReadOnce.Size = new Size(120, 30);
			buttonReadOnce.Click += new EventHandler(ButtonReadOnce_Click);

			buttonReadRaw = new Button();
			buttonReadRaw.Text = "Read Raw";
			buttonReadRaw.Location = new Point(138, 58);
			buttonReadRaw.Size = new Size(120, 30);
			buttonReadRaw.Click += new EventHandler(ButtonReadRaw_Click);

			labelDataAge = new Label();
			labelDataAge.Location = new Point(12, 96);
			labelDataAge.Size = new Size(248, 56);
			labelDataAge.ForeColor = Color.DimGray;

			groupCommands.Controls.Add(buttonStart);
			groupCommands.Controls.Add(buttonStop);
			groupCommands.Controls.Add(buttonReadOnce);
			groupCommands.Controls.Add(buttonReadRaw);
			groupCommands.Controls.Add(labelDataAge);

			// --- Chart -------------------------------------------------------
			chart = new TemperatureChart();
			chart.Capacity = ChartPoints;
			chart.Location = new Point(12, 240);
			chart.Size = new Size(796, 230);
			chart.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
			chart.Font = new Font("Segoe UI", 8.25F);

			// --- Log ---------------------------------------------------------
			Label labelLog = new Label();
			labelLog.Text = "Communication log (TX = sent to board, RX = received from board):";
			labelLog.Location = new Point(12, 482);
			labelLog.AutoSize = true;

			buttonClearLog = new Button();
			buttonClearLog.Text = "Clear Log";
			buttonClearLog.Location = new Point(718, 477);
			buttonClearLog.Size = new Size(90, 24);
			buttonClearLog.Anchor = AnchorStyles.Top | AnchorStyles.Right;
			buttonClearLog.Click += new EventHandler(ButtonClearLog_Click);

			textLog = new TextBox();
			textLog.Multiline = true;
			textLog.ReadOnly = true;
			textLog.ScrollBars = ScrollBars.Vertical;
			textLog.WordWrap = false;
			textLog.BackColor = SystemColors.Window;
			textLog.Font = new Font("Consolas", 9F);
			textLog.Location = new Point(12, 506);
			textLog.Size = new Size(796, 202);
			textLog.Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right;

			Controls.Add(groupConnection);
			Controls.Add(groupValues);
			Controls.Add(groupCommands);
			Controls.Add(chart);
			Controls.Add(labelLog);
			Controls.Add(buttonClearLog);
			Controls.Add(textLog);

			// Port presence check + "data age" display.
			uiTimer = new Timer();
			uiTimer.Interval = 1000;
			uiTimer.Tick += new EventHandler(UiTimer_Tick);
			uiTimer.Start();

			FormClosing += new FormClosingEventHandler(MainForm_FormClosing);

			ResumeLayout(false);
			PerformLayout();
		}

		// ------------------------------------------------------------------
		// Port list
		// ------------------------------------------------------------------
		private void RefreshPortList()
		{
			string previous = comboPorts.SelectedItem as string;
			List<string> names = new List<string>();

			try
			{
				foreach (string name in SerialPort.GetPortNames())
				{
					string clean = name.Trim();
					if (clean.Length > 0 && !names.Contains(clean))
						names.Add(clean);
				}
			}
			catch (Exception ex)
			{
				Log("ERROR: could not read COM port list: " + ex.Message);
			}

			names.Sort(ComparePortNames);

			comboPorts.BeginUpdate();
			comboPorts.Items.Clear();
			foreach (string name in names)
				comboPorts.Items.Add(name);
			comboPorts.EndUpdate();

			if (previous != null && names.Contains(previous))
				comboPorts.SelectedItem = previous;
			else if (comboPorts.Items.Count > 0)
				comboPorts.SelectedIndex = 0;

			if (names.Count == 0)
				Log("No COM ports found. Is the LaunchPad plugged into the DEBUG USB port?");
			else
				Log("COM ports: " + string.Join(", ", names.ToArray()));
		}

		// Sorts COM2 before COM10.
		private static int ComparePortNames(string a, string b)
		{
			int na = PortNumber(a);
			int nb = PortNumber(b);
			if (na >= 0 && nb >= 0)
				return na.CompareTo(nb);
			return string.Compare(a, b, StringComparison.OrdinalIgnoreCase);
		}

		private static int PortNumber(string name)
		{
			int n;
			if (name.StartsWith("COM", StringComparison.OrdinalIgnoreCase)
			    && int.TryParse(name.Substring(3), NumberStyles.None, CultureInfo.InvariantCulture, out n))
				return n;
			return -1;
		}

		// ------------------------------------------------------------------
		// Connect / disconnect
		// ------------------------------------------------------------------
		private bool IsConnected
		{
			get { return port != null && port.IsOpen; }
		}

		private void Connect()
		{
			string name = comboPorts.SelectedItem as string;
			if (string.IsNullOrEmpty(name))
			{
				MessageBox.Show(this, "Select a COM port first (press Refresh if the list is empty).",
					"Odev5 ADC", MessageBoxButtons.OK, MessageBoxIcon.Warning);
				return;
			}

			SerialPort newPort = new SerialPort(name, BaudRate, Parity.None, 8, StopBits.One);
			newPort.Handshake = Handshake.None;
			newPort.Encoding = Encoding.ASCII;
			newPort.NewLine = "\n";
			newPort.ReadTimeout = 500;
			newPort.WriteTimeout = 500;
			newPort.DtrEnable = false;
			newPort.RtsEnable = false;

			try
			{
				newPort.Open();
			}
			catch (UnauthorizedAccessException)
			{
				newPort.Dispose();
				ReportConnectError(name, "the port is in use by another program (close Odev4_UART, CCS terminal, PuTTY, etc.).");
				return;
			}
			catch (IOException ex)
			{
				newPort.Dispose();
				ReportConnectError(name, "the port does not exist or cannot be opened (" + ex.Message + ").");
				return;
			}
			catch (ArgumentException ex)
			{
				newPort.Dispose();
				ReportConnectError(name, "invalid port name (" + ex.Message + ").");
				return;
			}
			catch (InvalidOperationException ex)
			{
				newPort.Dispose();
				ReportConnectError(name, ex.Message);
				return;
			}

			// Work-around for a .NET Framework issue: if the USB device is unplugged
			// while open, the SerialStream finalizer can throw on the finalizer
			// thread and terminate the process.
			try
			{
				GC.SuppressFinalize(newPort.BaseStream);
			}
			catch (Exception)
			{
			}

			try
			{
				newPort.DiscardInBuffer();
				newPort.DiscardOutBuffer();
			}
			catch (Exception)
			{
			}

			rxLine.Length = 0;
			newPort.DataReceived += new SerialDataReceivedEventHandler(Port_DataReceived);
			newPort.ErrorReceived += new SerialErrorReceivedEventHandler(Port_ErrorReceived);
			port = newPort;

			haveMeasurement = false;
			ShowNoData();
			Log("Connected to " + name + " at " + BaudRate + " baud, 8N1. Waiting for measurements...");
			UpdateConnectionUi();
		}

		private void ReportConnectError(string name, string reason)
		{
			Log("ERROR: cannot open " + name + ": " + reason);
			MessageBox.Show(this, "Cannot open " + name + ":\r\n" + reason,
				"Odev5 ADC", MessageBoxButtons.OK, MessageBoxIcon.Error);
			RefreshPortList();
		}

		private void Disconnect(string reason)
		{
			SerialPort oldPort = port;
			port = null;

			if (oldPort != null)
			{
				oldPort.DataReceived -= new SerialDataReceivedEventHandler(Port_DataReceived);
				oldPort.ErrorReceived -= new SerialErrorReceivedEventHandler(Port_ErrorReceived);
				try
				{
					if (oldPort.IsOpen)
						oldPort.Close();
				}
				catch (Exception ex)
				{
					// Expected when the cable was pulled; the handle is gone already.
					Log("Note: error while closing port: " + ex.Message);
				}
				try
				{
					oldPort.Dispose();
				}
				catch (Exception)
				{
				}
				Log(reason);
			}

			rxLine.Length = 0;
			UpdateConnectionUi();
			UpdateDataAge();
		}

		private void HandleConnectionLost(string detail)
		{
			if (port == null)
				return;
			string name = port.PortName;
			Disconnect("CONNECTION LOST on " + name + ": " + detail);
			RefreshPortList();
		}

		private void UpdateConnectionUi()
		{
			bool connected = IsConnected;

			buttonConnect.Text = connected ? "Disconnect" : "Connect";
			comboPorts.Enabled = !connected;
			buttonRefresh.Enabled = !connected;
			buttonStart.Enabled = connected;
			buttonStop.Enabled = connected;
			buttonReadOnce.Enabled = connected;
			buttonReadRaw.Enabled = connected;

			if (connected)
			{
				labelStatus.Text = "CONNECTED - " + port.PortName + ", " + BaudRate + " baud, 8N1";
				labelStatus.ForeColor = Color.DarkGreen;
			}
			else
			{
				labelStatus.Text = "DISCONNECTED";
				labelStatus.ForeColor = Color.Firebrick;
			}

			// Values from an earlier connection stay visible but greyed out.
			Color valueColor = (connected && haveMeasurement) ? Color.Black : Color.Gray;
			labelAdcValue.ForeColor = valueColor;
			labelTempValue.ForeColor = valueColor;
		}

		// ------------------------------------------------------------------
		// Sending
		// ------------------------------------------------------------------
		private bool SendLine(string line)
		{
			if (!IsConnected)
			{
				Log("Not connected - nothing sent.");
				UpdateConnectionUi();
				return false;
			}

			byte[] data = Encoding.ASCII.GetBytes(line + "\n");
			try
			{
				port.Write(data, 0, data.Length);
				Log("TX: " + line);
				return true;
			}
			catch (TimeoutException)
			{
				Log("ERROR: write timed out, the board did not accept data.");
				return false;
			}
			catch (IOException ex)
			{
				HandleConnectionLost(ex.Message);
			}
			catch (UnauthorizedAccessException ex)
			{
				HandleConnectionLost(ex.Message);
			}
			catch (InvalidOperationException ex)
			{
				HandleConnectionLost(ex.Message);
			}
			return false;
		}

		// ------------------------------------------------------------------
		// Receiving (runs on a thread-pool thread, marshalled to the UI)
		// ------------------------------------------------------------------
		private void Port_DataReceived(object sender, SerialDataReceivedEventArgs e)
		{
			SerialPort source = sender as SerialPort;
			string chunk;
			try
			{
				if (source == null || !source.IsOpen)
					return;
				chunk = source.ReadExisting();
			}
			catch (Exception)
			{
				return;     // port closed/unplugged; the UI timer reports it
			}

			if (chunk.Length == 0)
				return;

			// BeginInvoke (not Invoke) so that closing the port on the UI thread
			// can never deadlock with this handler.
			try
			{
				BeginInvoke(new Action<string>(ProcessReceived), chunk);
			}
			catch (InvalidOperationException)
			{
			}
		}

		private void Port_ErrorReceived(object sender, SerialErrorReceivedEventArgs e)
		{
			string text = "UART error reported by driver: " + e.EventType;
			try
			{
				BeginInvoke(new Action<string>(Log), text);
			}
			catch (InvalidOperationException)
			{
			}
		}

		// Chunks can contain part of a line or several lines; complete lines
		// are handled one by one, the rest waits for the next chunk.
		private void ProcessReceived(string chunk)
		{
			foreach (char c in chunk)
			{
				if (c == '\n')
				{
					HandleLine(rxLine.ToString());
					rxLine.Length = 0;
				}
				else if (c != '\r')
				{
					rxLine.Append(c);
					if (rxLine.Length >= MaxRxLineLength)
					{
						Log("RX (discarded, no line end after " + MaxRxLineLength + " characters)");
						rxLine.Length = 0;
					}
				}
			}
		}

		private void HandleLine(string line)
		{
			if (line.Length == 0)
				return;

			if (SensorProtocol.IsMeasurementLine(line))
			{
				int adc;
				double temp;
				if (SensorProtocol.TryParseMeasurement(line, out adc, out temp))
				{
					Log("RX: " + line);
					ShowMeasurement(adc, temp);
				}
				else
				{
					malformedCount++;
					Log("RX (malformed measurement, ignored): " + line);
					UpdateCounters();
				}
				return;
			}

			Log("RX: " + line);
		}

		// ------------------------------------------------------------------
		// Display
		// ------------------------------------------------------------------
		private void ShowMeasurement(int adc, double temp)
		{
			haveMeasurement = true;
			lastMeasurementTime = DateTime.Now;
			measurementCount++;

			labelAdcValue.Text = adc.ToString(CultureInfo.InvariantCulture);
			labelTempValue.Text = SensorProtocol.FormatTemp(temp) + " °C";
			labelLastTime.Text = "Last measurement: " +
				lastMeasurementTime.ToString("HH:mm:ss", CultureInfo.InvariantCulture);

			chart.AddValue(temp);
			UpdateConnectionUi();
			UpdateCounters();
			UpdateDataAge();
		}

		private void ShowNoData()
		{
			labelAdcValue.Text = "----";
			labelTempValue.Text = "--.- °C";
			labelLastTime.Text = "Last measurement: none yet";
			labelAdcValue.ForeColor = Color.Gray;
			labelTempValue.ForeColor = Color.Gray;
			UpdateCounters();
			UpdateDataAge();
		}

		private void UpdateCounters()
		{
			labelCounters.Text = "Measurements received: " + measurementCount +
				"    Malformed lines: " + malformedCount +
				"    Chart: " + chart.Count + "/" + ChartPoints;
		}

		private void UpdateDataAge()
		{
			if (!IsConnected)
			{
				labelDataAge.Text = "Not connected.";
				labelDataAge.ForeColor = Color.DimGray;
				return;
			}
			if (!haveMeasurement)
			{
				labelDataAge.Text = "Connected, no measurement received yet.\r\nPress Start Streaming or Read Once.";
				labelDataAge.ForeColor = Color.DarkOrange;
				return;
			}

			int age = (int)(DateTime.Now - lastMeasurementTime).TotalSeconds;
			if (age >= StaleSeconds)
			{
				labelDataAge.Text = "No new data for " + age + " s.\r\nStreaming stopped or board not running.";
				labelDataAge.ForeColor = Color.DarkOrange;
			}
			else
			{
				labelDataAge.Text = "Receiving data.";
				labelDataAge.ForeColor = Color.DarkGreen;
			}
		}

		// ------------------------------------------------------------------
		// Event handlers
		// ------------------------------------------------------------------
		private void ButtonRefresh_Click(object sender, EventArgs e)
		{
			RefreshPortList();
		}

		private void ButtonConnect_Click(object sender, EventArgs e)
		{
			if (IsConnected)
				Disconnect("Disconnected.");
			else
				Connect();
		}

		private void ButtonStart_Click(object sender, EventArgs e)
		{
			SendLine("START");
		}

		private void ButtonStop_Click(object sender, EventArgs e)
		{
			SendLine("STOP");
		}

		private void ButtonReadOnce_Click(object sender, EventArgs e)
		{
			SendLine("READ");
		}

		private void ButtonReadRaw_Click(object sender, EventArgs e)
		{
			SendLine("RAW");
		}

		private void ButtonClearLog_Click(object sender, EventArgs e)
		{
			textLog.Clear();
		}

		private void UiTimer_Tick(object sender, EventArgs e)
		{
			if (port != null)
			{
				bool stillPresent = false;
				try
				{
					foreach (string name in SerialPort.GetPortNames())
					{
						if (string.Equals(name.Trim(), port.PortName, StringComparison.OrdinalIgnoreCase))
						{
							stillPresent = true;
							break;
						}
					}
				}
				catch (Exception)
				{
					stillPresent = true;    // cannot tell; do not disconnect
				}

				if (!stillPresent)
					HandleConnectionLost("the COM port disappeared (USB cable unplugged?).");
				else if (!port.IsOpen)
					HandleConnectionLost("the port was closed by the system.");
			}

			UpdateDataAge();
		}

		private void MainForm_FormClosing(object sender, FormClosingEventArgs e)
		{
			uiTimer.Stop();
			if (port != null)
				Disconnect("Port released, program closing.");
		}

		// ------------------------------------------------------------------
		// Log
		// ------------------------------------------------------------------
		private void Log(string message)
		{
			if (textLog == null || textLog.IsDisposed)
				return;

			if (textLog.TextLength > MaxLogLength)
				textLog.Text = textLog.Text.Substring(textLog.TextLength - MaxLogLength / 2);

			textLog.AppendText(DateTime.Now.ToString("HH:mm:ss.fff", CultureInfo.InvariantCulture)
				+ "  " + message + Environment.NewLine);
		}
	}
}

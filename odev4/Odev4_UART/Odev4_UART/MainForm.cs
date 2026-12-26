/*
 * Odev4_UART - MainForm.cs
 *
 * Windows Forms front end that talks to the Tiva C LaunchPad (EK-TM4C123GXL)
 * over the ICDI USB virtual COM port (UART0, 115200 8N1, no handshake).
 *
 * Protocol (one command per line, terminated with '\n'):
 *   TIME:HH:MM:SS   set the software clock on the board
 *   TEXT:message    show up to 16 characters on LCD row 2 ("TEXT:" clears it)
 * The board answers with "OK ..." or "ERR ..." lines, which are shown in the log.
 *
 * The user interface is built in code (no *.Designer.cs file), so there is
 * no InitializeComponent method that the SharpDevelop designer could
 * duplicate or overwrite.
 */
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace Odev4_UART
{
	public class MainForm : Form
	{
		private const int BaudRate = 115200;
		private const int LcdWidth = 16;
		private const int MaxLogLength = 60000;
		private const int MaxRxLineLength = 512;

		private static readonly Regex TimePattern =
			new Regex("^([01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9]$");

		// Controls
		private ComboBox comboPorts;
		private Button buttonRefresh;
		private Button buttonConnect;
		private Label labelStatus;
		private TextBox textTime;
		private Button buttonSendTime;
		private Button buttonSendPcTime;
		private TextBox textMessage;
		private Label labelMessageCount;
		private Button buttonSendMessage;
		private Button buttonClearLcdText;
		private TextBox textLog;
		private Button buttonClearLog;
		private Timer portWatchTimer;

		// Serial state. 'port' is only touched on the UI thread, except inside
		// the DataReceived/ErrorReceived handlers which use their 'sender'.
		private SerialPort port;
		private readonly StringBuilder rxLine = new StringBuilder();

		public MainForm()
		{
			BuildUi();
			RefreshPortList();
			UpdateConnectionUi();
			Log("Program started. Select the 'Stellaris Virtual Serial Port' COM port and press Connect.");
		}

		// ------------------------------------------------------------------
		// User interface construction
		// ------------------------------------------------------------------
		private void BuildUi()
		{
			SuspendLayout();

			Text = "Odev4 UART - Tiva C LCD";
			ClientSize = new Size(600, 560);
			MinimumSize = new Size(616, 520);
			StartPosition = FormStartPosition.CenterScreen;
			Font = new Font("Segoe UI", 9F);

			// --- Connection --------------------------------------------------
			GroupBox groupConnection = new GroupBox();
			groupConnection.Text = "Connection (115200, 8N1, no handshake)";
			groupConnection.Location = new Point(12, 10);
			groupConnection.Size = new Size(576, 86);
			groupConnection.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			Label labelPort = new Label();
			labelPort.Text = "COM port:";
			labelPort.Location = new Point(12, 27);
			labelPort.AutoSize = true;

			comboPorts = new ComboBox();
			comboPorts.DropDownStyle = ComboBoxStyle.DropDownList;
			comboPorts.Location = new Point(80, 23);
			comboPorts.Size = new Size(130, 23);

			buttonRefresh = new Button();
			buttonRefresh.Text = "Refresh";
			buttonRefresh.Location = new Point(218, 22);
			buttonRefresh.Size = new Size(90, 26);
			buttonRefresh.Click += new EventHandler(ButtonRefresh_Click);

			buttonConnect = new Button();
			buttonConnect.Text = "Connect";
			buttonConnect.Location = new Point(316, 22);
			buttonConnect.Size = new Size(100, 26);
			buttonConnect.Click += new EventHandler(ButtonConnect_Click);

			labelStatus = new Label();
			labelStatus.Location = new Point(12, 56);
			labelStatus.Size = new Size(550, 20);
			labelStatus.Font = new Font("Segoe UI", 9F, FontStyle.Bold);

			groupConnection.Controls.Add(labelPort);
			groupConnection.Controls.Add(comboPorts);
			groupConnection.Controls.Add(buttonRefresh);
			groupConnection.Controls.Add(buttonConnect);
			groupConnection.Controls.Add(labelStatus);

			// --- Time --------------------------------------------------------
			GroupBox groupTime = new GroupBox();
			groupTime.Text = "Time (HH:mm:ss, 24-hour)";
			groupTime.Location = new Point(12, 102);
			groupTime.Size = new Size(576, 60);
			groupTime.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			textTime = new TextBox();
			textTime.Location = new Point(12, 24);
			textTime.Size = new Size(100, 23);
			textTime.MaxLength = 8;
			textTime.Text = DateTime.Now.ToString("HH:mm:ss", CultureInfo.InvariantCulture);
			textTime.KeyDown += new KeyEventHandler(TextTime_KeyDown);

			buttonSendTime = new Button();
			buttonSendTime.Text = "Send Time";
			buttonSendTime.Location = new Point(120, 22);
			buttonSendTime.Size = new Size(110, 26);
			buttonSendTime.Click += new EventHandler(ButtonSendTime_Click);

			buttonSendPcTime = new Button();
			buttonSendPcTime.Text = "Send PC Time";
			buttonSendPcTime.Location = new Point(238, 22);
			buttonSendPcTime.Size = new Size(120, 26);
			buttonSendPcTime.Click += new EventHandler(ButtonSendPcTime_Click);

			groupTime.Controls.Add(textTime);
			groupTime.Controls.Add(buttonSendTime);
			groupTime.Controls.Add(buttonSendPcTime);

			// --- Message -----------------------------------------------------
			GroupBox groupMessage = new GroupBox();
			groupMessage.Text = "LCD message (max 16 characters, Turkish letters sent as ASCII)";
			groupMessage.Location = new Point(12, 168);
			groupMessage.Size = new Size(576, 60);
			groupMessage.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

			textMessage = new TextBox();
			textMessage.Location = new Point(12, 24);
			textMessage.Size = new Size(160, 23);
			textMessage.MaxLength = LcdWidth;
			textMessage.Font = new Font("Consolas", 10F);
			textMessage.TextChanged += new EventHandler(TextMessage_TextChanged);
			textMessage.KeyDown += new KeyEventHandler(TextMessage_KeyDown);

			labelMessageCount = new Label();
			labelMessageCount.Location = new Point(176, 28);
			labelMessageCount.Size = new Size(44, 20);

			buttonSendMessage = new Button();
			buttonSendMessage.Text = "Send Message";
			buttonSendMessage.Location = new Point(222, 22);
			buttonSendMessage.Size = new Size(120, 26);
			buttonSendMessage.Click += new EventHandler(ButtonSendMessage_Click);

			buttonClearLcdText = new Button();
			buttonClearLcdText.Text = "Clear LCD Message";
			buttonClearLcdText.Location = new Point(350, 22);
			buttonClearLcdText.Size = new Size(140, 26);
			buttonClearLcdText.Click += new EventHandler(ButtonClearLcdText_Click);

			groupMessage.Controls.Add(textMessage);
			groupMessage.Controls.Add(labelMessageCount);
			groupMessage.Controls.Add(buttonSendMessage);
			groupMessage.Controls.Add(buttonClearLcdText);

			// --- Log ---------------------------------------------------------
			Label labelLog = new Label();
			labelLog.Text = "Communication log (TX = sent to board, RX = reply from board):";
			labelLog.Location = new Point(12, 236);
			labelLog.AutoSize = true;

			buttonClearLog = new Button();
			buttonClearLog.Text = "Clear Log";
			buttonClearLog.Location = new Point(498, 231);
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
			textLog.Location = new Point(12, 260);
			textLog.Size = new Size(576, 288);
			textLog.Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right;

			Controls.Add(groupConnection);
			Controls.Add(groupTime);
			Controls.Add(groupMessage);
			Controls.Add(labelLog);
			Controls.Add(buttonClearLog);
			Controls.Add(textLog);

			// Detects a removed USB cable / closed port while connected.
			portWatchTimer = new Timer();
			portWatchTimer.Interval = 1000;
			portWatchTimer.Tick += new EventHandler(PortWatchTimer_Tick);
			portWatchTimer.Start();

			FormClosing += new FormClosingEventHandler(MainForm_FormClosing);

			UpdateMessageCount();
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
					"Odev4 UART", MessageBoxButtons.OK, MessageBoxIcon.Warning);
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
				ReportConnectError(name, "the port is in use by another program (close CCS terminal, PuTTY, etc.).");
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
			// thread and terminate the process. Suppressing it avoids that crash.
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

			Log("Connected to " + name + " at " + BaudRate + " baud, 8N1.");
			UpdateConnectionUi();
		}

		private void ReportConnectError(string name, string reason)
		{
			Log("ERROR: cannot open " + name + ": " + reason);
			MessageBox.Show(this, "Cannot open " + name + ":\r\n" + reason,
				"Odev4 UART", MessageBoxButtons.OK, MessageBoxIcon.Error);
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
			buttonSendTime.Enabled = connected;
			buttonSendPcTime.Enabled = connected;
			buttonSendMessage.Enabled = connected;
			buttonClearLcdText.Enabled = connected;

			if (connected)
			{
				labelStatus.Text = "Status: CONNECTED - " + port.PortName + ", " + BaudRate + " baud, 8N1";
				labelStatus.ForeColor = Color.DarkGreen;
			}
			else
			{
				labelStatus.Text = "Status: DISCONNECTED";
				labelStatus.ForeColor = Color.Firebrick;
			}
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

		private void SendTime(string time)
		{
			time = time.Trim();
			if (!TimePattern.IsMatch(time))
			{
				Log("Invalid time '" + time + "'. Use HH:mm:ss, e.g. 15:30:45.");
				MessageBox.Show(this, "Invalid time. Use 24-hour HH:mm:ss, for example 15:30:45.",
					"Odev4 UART", MessageBoxButtons.OK, MessageBoxIcon.Warning);
				textTime.Focus();
				textTime.SelectAll();
				return;
			}
			SendLine("TIME:" + time);
		}

		private void SendMessage()
		{
			string original = textMessage.Text;
			if (original.Trim().Length == 0)
			{
				Log("Message is empty. Use 'Clear LCD Message' to blank row 2.");
				textMessage.Focus();
				return;
			}

			string lcdText = ToLcdText(original);
			if (lcdText.Length > LcdWidth)
			{
				lcdText = lcdText.Substring(0, LcdWidth);
				Log("Message cut to " + LcdWidth + " characters.");
			}
			if (lcdText != original)
				Log("Converted for LCD: '" + original + "' -> '" + lcdText + "'");

			SendLine("TEXT:" + lcdText);
		}

		/// <summary>
		/// Converts text to characters the HD44780 (ROM A00) can show.
		/// Turkish letters become their closest ASCII letter; any other
		/// character outside printable ASCII becomes '?'. Backslash and '~'
		/// are also replaced because the LCD shows them as a Yen sign / arrow.
		/// </summary>
		public static string ToLcdText(string text)
		{
			StringBuilder sb = new StringBuilder(text.Length);
			foreach (char c in text)
			{
				switch (c)
				{
					case 'ç': sb.Append('c'); break;   // c cedilla
					case 'Ç': sb.Append('C'); break;
					case 'ğ': sb.Append('g'); break;   // soft g
					case 'Ğ': sb.Append('G'); break;
					case 'ı': sb.Append('i'); break;   // dotless i
					case 'İ': sb.Append('I'); break;   // dotted capital I
					case 'ö': sb.Append('o'); break;   // o umlaut
					case 'Ö': sb.Append('O'); break;
					case 'ş': sb.Append('s'); break;   // s cedilla
					case 'Ş': sb.Append('S'); break;
					case 'ü': sb.Append('u'); break;   // u umlaut
					case 'Ü': sb.Append('U'); break;
					default:
						if (c < ' ' || c > '}' || c == '\\')
							sb.Append('?');
						else
							sb.Append(c);
						break;
				}
			}
			return sb.ToString();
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
				return;     // port closed/unplugged; the watch timer reports it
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

		private void ProcessReceived(string chunk)
		{
			foreach (char c in chunk)
			{
				if (c == '\n')
				{
					LogRxLine();
				}
				else if (c != '\r')
				{
					rxLine.Append(c);
					if (rxLine.Length >= MaxRxLineLength)
						LogRxLine();
				}
			}
		}

		private void LogRxLine()
		{
			if (rxLine.Length > 0)
				Log("RX: " + rxLine.ToString());
			rxLine.Length = 0;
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

		private void ButtonSendTime_Click(object sender, EventArgs e)
		{
			SendTime(textTime.Text);
		}

		private void ButtonSendPcTime_Click(object sender, EventArgs e)
		{
			string now = DateTime.Now.ToString("HH:mm:ss", CultureInfo.InvariantCulture);
			textTime.Text = now;
			SendTime(now);
		}

		private void ButtonSendMessage_Click(object sender, EventArgs e)
		{
			SendMessage();
		}

		private void ButtonClearLcdText_Click(object sender, EventArgs e)
		{
			SendLine("TEXT:");
		}

		private void ButtonClearLog_Click(object sender, EventArgs e)
		{
			textLog.Clear();
		}

		private void TextTime_KeyDown(object sender, KeyEventArgs e)
		{
			if (e.KeyCode == Keys.Enter)
			{
				e.SuppressKeyPress = true;
				if (IsConnected)
					SendTime(textTime.Text);
			}
		}

		private void TextMessage_KeyDown(object sender, KeyEventArgs e)
		{
			if (e.KeyCode == Keys.Enter)
			{
				e.SuppressKeyPress = true;
				if (IsConnected)
					SendMessage();
			}
		}

		private void TextMessage_TextChanged(object sender, EventArgs e)
		{
			UpdateMessageCount();
		}

		private void UpdateMessageCount()
		{
			labelMessageCount.Text = textMessage.Text.Length + "/" + LcdWidth;
		}

		private void PortWatchTimer_Tick(object sender, EventArgs e)
		{
			if (port == null)
				return;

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

		private void MainForm_FormClosing(object sender, FormClosingEventArgs e)
		{
			portWatchTimer.Stop();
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

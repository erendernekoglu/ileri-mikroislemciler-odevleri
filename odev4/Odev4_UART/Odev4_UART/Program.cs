/*
 * Odev4_UART - Program.cs
 * Application entry point.
 */
using System;
using System.Threading;
using System.Windows.Forms;

namespace Odev4_UART
{
	internal sealed class Program
	{
		[STAThread]
		private static void Main(string[] args)
		{
			Application.EnableVisualStyles();
			Application.SetCompatibleTextRenderingDefault(false);
			Application.ThreadException += new ThreadExceptionEventHandler(Application_ThreadException);
			Application.Run(new MainForm());
		}

		// Last-resort handler so an unexpected error is shown instead of
		// silently terminating the program.
		private static void Application_ThreadException(object sender, ThreadExceptionEventArgs e)
		{
			MessageBox.Show("Unexpected error:\r\n" + e.Exception.Message,
				"Odev4 UART", MessageBoxButtons.OK, MessageBoxIcon.Error);
		}
	}
}

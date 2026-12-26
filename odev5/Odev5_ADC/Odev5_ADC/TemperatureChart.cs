/*
 * Odev5_ADC - TemperatureChart.cs
 *
 * Small double-buffered GDI+ line chart for the last N temperature values.
 * Written by hand because System.Windows.Forms.DataVisualization is not
 * part of the .NET Framework 4.0 Client Profile.
 */
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.Windows.Forms;

namespace Odev5_ADC
{
	public class TemperatureChart : Control
	{
		private readonly List<double> values = new List<double>();
		private int capacity = 60;
		private string emptyText = "Waiting for measurements from the board...";

		public TemperatureChart()
		{
			SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
			         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
			BackColor = Color.White;
		}

		public int Capacity
		{
			get { return capacity; }
			set { capacity = Math.Max(2, value); Trim(); Invalidate(); }
		}

		public string EmptyText
		{
			get { return emptyText; }
			set { emptyText = value; Invalidate(); }
		}

		public int Count
		{
			get { return values.Count; }
		}

		public void AddValue(double value)
		{
			values.Add(value);
			Trim();
			Invalidate();
		}

		public void ClearValues()
		{
			values.Clear();
			Invalidate();
		}

		private void Trim()
		{
			if (values.Count > capacity)
				values.RemoveRange(0, values.Count - capacity);
		}

		protected override void OnPaint(PaintEventArgs e)
		{
			Graphics g = e.Graphics;
			g.Clear(BackColor);
			g.SmoothingMode = SmoothingMode.AntiAlias;

			const int left = 52, right = 12, top = 24, bottom = 22;
			Rectangle plot = new Rectangle(left, top,
				Math.Max(10, Width - left - right), Math.Max(10, Height - top - bottom));

			using (Font titleFont = new Font(Font.FontFamily, 9F, FontStyle.Bold))
			{
				g.DrawString("Die temperature (°C) - last " + capacity + " measurements",
					titleFont, Brushes.Black, left, 4);
			}

			using (Pen border = new Pen(Color.Gray))
				g.DrawRectangle(border, plot);

			if (values.Count == 0)
			{
				using (StringFormat sf = new StringFormat())
				{
					sf.Alignment = StringAlignment.Center;
					sf.LineAlignment = StringAlignment.Center;
					g.DrawString(emptyText, Font, Brushes.Gray, plot, sf);
				}
				return;
			}

			// Y range: data range with padding (at least 2 degrees), snapped to a
			// "nice" grid step so that the axis labels are round numbers.
			double min = double.MaxValue, max = double.MinValue;
			foreach (double v in values)
			{
				if (v < min) min = v;
				if (v > max) max = v;
			}
			double mid = (min + max) / 2.0;
			double span = Math.Max(2.0, (max - min) + 1.0);
			double[] steps = { 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0 };
			double step = steps[steps.Length - 1];
			foreach (double s in steps)
			{
				if (span / s <= 6.0)
				{
					step = s;
					break;
				}
			}
			double yMin = Math.Floor((mid - span / 2.0) / step) * step;
			double yMax = Math.Ceiling((mid + span / 2.0) / step) * step;
			int gridLines = Math.Max(1, (int)Math.Round((yMax - yMin) / step));

			// Horizontal grid with labels.
			using (Pen grid = new Pen(Color.FromArgb(225, 225, 225)))
			{
				for (int i = 0; i <= gridLines; i++)
				{
					double yv = yMin + step * i;
					float y = ValueToY(yv, yMin, yMax, plot);
					g.DrawLine(grid, plot.Left + 1, y, plot.Right - 1, y);
					string label = yv.ToString("0.0", CultureInfo.InvariantCulture);
					SizeF size = g.MeasureString(label, Font);
					g.DrawString(label, Font, Brushes.DimGray, plot.Left - size.Width - 4, y - size.Height / 2);
				}
			}

			// X axis: slot 0 = oldest possible, slot capacity-1 = newest (right edge).
			string xLabel = "oldest  ←  time  →  newest";
			SizeF xs = g.MeasureString(xLabel, Font);
			g.DrawString(xLabel, Font, Brushes.DimGray, plot.Left + (plot.Width - xs.Width) / 2, plot.Bottom + 3);

			int offset = capacity - values.Count;
			PointF[] points = new PointF[values.Count];
			for (int i = 0; i < values.Count; i++)
			{
				float x = plot.Left + (float)(plot.Width - 1) * (offset + i) / (capacity - 1);
				points[i] = new PointF(x, ValueToY(values[i], yMin, yMax, plot));
			}

			using (Pen line = new Pen(Color.FromArgb(200, 40, 40), 2F))
			{
				if (points.Length >= 2)
					g.DrawLines(line, points);
			}
			using (Brush dot = new SolidBrush(Color.FromArgb(200, 40, 40)))
			{
				foreach (PointF p in points)
					g.FillEllipse(dot, p.X - 2.5F, p.Y - 2.5F, 5F, 5F);
			}

			// Latest value next to the last point.
			PointF last = points[points.Length - 1];
			string lastText = values[values.Count - 1].ToString("0.0", CultureInfo.InvariantCulture);
			SizeF ls = g.MeasureString(lastText, Font);
			g.DrawString(lastText, Font, Brushes.Black, Math.Min(last.X - ls.Width / 2, plot.Right - ls.Width), last.Y - ls.Height - 4);
		}

		private static float ValueToY(double value, double yMin, double yMax, Rectangle plot)
		{
			double frac = (value - yMin) / (yMax - yMin);
			return (float)(plot.Bottom - 1 - frac * (plot.Height - 2));
		}
	}
}

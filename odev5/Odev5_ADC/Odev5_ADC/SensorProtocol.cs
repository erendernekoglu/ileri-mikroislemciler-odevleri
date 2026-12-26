/*
 * Odev5_ADC - SensorProtocol.cs
 *
 * Parses measurement lines sent by the Tiva C firmware:
 *     ADC:1850,TEMP:32.5
 * ADC  = averaged 12-bit ADC code (0..4095)
 * TEMP = die temperature in degrees Celsius, '.' as decimal separator
 *
 * Parsing always uses CultureInfo.InvariantCulture, so it also works on
 * Turkish Windows where the decimal separator is ','.
 */
using System;
using System.Globalization;

namespace Odev5_ADC
{
	public static class SensorProtocol
	{
		public const int AdcMax = 4095;

		// Range the firmware formula can produce: 147.5 - 247.5*code/4096.
		public const double TempMin = -100.0;
		public const double TempMax = 147.5;

		/// <summary>True when the line looks like a measurement (starts with "ADC:").</summary>
		public static bool IsMeasurementLine(string line)
		{
			return line != null && line.StartsWith("ADC:", StringComparison.Ordinal);
		}

		/// <summary>
		/// Parses "ADC:&lt;int&gt;,TEMP:&lt;decimal&gt;". Returns false for anything
		/// malformed or out of range; adc/temp are then 0.
		/// </summary>
		public static bool TryParseMeasurement(string line, out int adc, out double temp)
		{
			adc = 0;
			temp = 0.0;

			if (!IsMeasurementLine(line))
				return false;

			string[] parts = line.Trim().Split(',');
			if (parts.Length != 2)
				return false;

			if (!parts[0].StartsWith("ADC:", StringComparison.Ordinal) ||
			    !parts[1].StartsWith("TEMP:", StringComparison.Ordinal))
				return false;

			string adcText = parts[0].Substring(4);
			string tempText = parts[1].Substring(5);

			int adcValue;
			if (adcText.Length == 0 ||
			    !int.TryParse(adcText, NumberStyles.None, CultureInfo.InvariantCulture, out adcValue))
				return false;
			if (adcValue < 0 || adcValue > AdcMax)
				return false;

			double tempValue;
			if (tempText.Length == 0 ||
			    !double.TryParse(tempText, NumberStyles.AllowLeadingSign | NumberStyles.AllowDecimalPoint,
			                     CultureInfo.InvariantCulture, out tempValue))
				return false;
			if (tempValue < TempMin || tempValue > TempMax)
				return false;

			adc = adcValue;
			temp = tempValue;
			return true;
		}

		/// <summary>Same conversion as the firmware, for display/cross-checking.</summary>
		public static double AdcToCelsius(int adc)
		{
			return 147.5 - (75.0 * 3.3 * adc) / 4096.0;
		}

		public static string FormatTemp(double temp)
		{
			return temp.ToString("0.0", CultureInfo.InvariantCulture);
		}
	}
}

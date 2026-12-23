using Godot;

// A component's script: its virtuals are the engine's _ready(host) and _attribute_changed().
public partial class UiBar : HtmlComponent
{
	public static int ReadyCalls;
	public static string LastValue = "";

	public override void _Ready(HtmlElement host)
	{
		ReadyCalls++;
		LastValue = host.GetAttribute("value");
	}

	public double ScaleX() => double.Parse(LastValue, System.Globalization.CultureInfo.InvariantCulture);
}

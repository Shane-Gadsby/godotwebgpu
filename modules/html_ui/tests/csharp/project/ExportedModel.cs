using Godot;

// The same members, exported: [Export] puts a property in the script's property list, which is what Object.get() reads.
public partial class ExportedModel : RefCounted
{
	[Export] public int Gold { get; set; } = 120;
	public void Buy() => Gold -= 40;
}

using Godot;

// A model written the C# way: PascalCase members. The page names them as they are written here.
public partial class CsModel : RefCounted
{
	public int Gold { get; set; } = 120;
	public int Selected { get; set; } = -1;
	public int NoteCount { get; set; }
	public string LastEventType { get; set; } = "";
	public Godot.Collections.Array<Godot.Collections.Dictionary> Items { get; set; } = new()
	{
		new Godot.Collections.Dictionary { { "id", 1 }, { "name", "Lantern" } },
		new Godot.Collections.Dictionary { { "id", 2 }, { "name", "Rope" } },
	};

	public void Buy() => Gold -= 40;
	public void Select(int id) => Selected = id;

	public void Note(HtmlEvent e)
	{
		NoteCount++;
		LastEventType = e.Type;
	}
}

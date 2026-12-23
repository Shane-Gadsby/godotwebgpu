using Godot;

// The view itself as the handler target and the model (the `model = self` pattern of the guide).
public partial class ShopView : HtmlView
{
	[Signal] public delegate void LeftShopEventHandler();

	public int Gold { get; set; } = 120;
	public int Selected { get; set; } = -1;
	public Godot.Collections.Array<Godot.Collections.Dictionary> Items { get; set; } = new()
	{
		new Godot.Collections.Dictionary { { "id", 1 }, { "name", "Lantern" } },
		new Godot.Collections.Dictionary { { "id", 2 }, { "name", "Rope" } },
	};

	public void Select(int id) => Selected = id;
	public void LeaveNow() => EmitSignal(SignalName.LeftShop);
}

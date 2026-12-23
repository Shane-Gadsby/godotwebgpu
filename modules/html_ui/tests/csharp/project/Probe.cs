using System;
using System.Collections.Generic;
using Godot;

// Every check prints "CHECK ok" or "CHECK FAIL"; the run ends with the number of failures (HTML_UI_CSHARP_FAILURES=n).
public partial class Probe : Node
{
	int _failures;

	void Check(bool condition, string name, string detail = "")
	{
		if (!condition)
		{
			_failures++;
		}
		GD.Print((condition ? "CHECK ok   " : "CHECK FAIL ") + name + (condition || detail == "" ? "" : " : " + detail));
	}

	HtmlView NewView(string html)
	{
		var view = new HtmlView { Size = new Vector2(800, 600) };
		AddChild(view);
		view.LoadHtmlString(html);
		view.ProcessFrameForTest(0.016);
		return view;
	}

	static string Text(HtmlView view, string id) => view.GetElementById(id)?.TextContent ?? "<no element>";

	public override void _Ready()
	{
		try
		{
			Run();
		}
		catch (Exception e)
		{
			_failures++;
			GD.Print("CHECK FAIL exception : " + e);
		}
		GD.Print("HTML_UI_CSHARP_FAILURES=" + _failures);
		GetTree().Quit(_failures > 0 ? 1 : 0);
	}

	void Run()
	{
		// 1. The API: a view made from C#, a page, an element read.
		var view = NewView("<h1 id=\"title\">Shop</h1>");
		Check(Text(view, "title") == "Shop", "HtmlView, LoadHtmlString and GetElementById work from C#", Text(view, "title"));

		// 2. A C# object as the model, the page written with the C# names.
		const string pascalPage = @"
			<span id=""gold"">{{ Gold }}</span>
			<button id=""buy"" on:click=""Buy"">Buy</button>
			<button id=""note"" on:click=""Note"">Note</button>
			<ul><template bind:for=""item in Items"" bind:key=""item.id"">
				<li id=""row{{ item.id }}"" bind:class.selected=""item.id == Selected"" on:click=""Select(item.id)"">{{ item.name }}</li>
			</template></ul>";
		view = NewView(pascalPage);
		var model = new CsModel();
		view.Model = model;
		view.ProcessFrameForTest(0.016);
		Check(Text(view, "gold") == "120", "{{ Gold }} reads a C# property of a GodotObject model", Text(view, "gold"));
		Check(view.QuerySelectorAll("li").Count == 2, "bind:for over a Godot.Collections.Array property", view.QuerySelectorAll("li").Count.ToString());
		view.GetElementById("buy").Click();
		view.ProcessFrameForTest(0.016);
		Check(model.Gold == 80, "on:click=\"Buy\" calls the C# method by its C# name", model.Gold.ToString());
		view.NotifyChanged("Gold");
		view.ProcessFrameForTest(0.016);
		Check(Text(view, "gold") == "80", "NotifyChanged(\"Gold\") updates {{ Gold }}", Text(view, "gold"));
		view.GetElementById("row2")?.Click();
		view.ProcessFrameForTest(0.016);
		Check(model.Selected == 2, "on:click=\"Select(item.id)\" passes the row's value to a C# method", model.Selected.ToString());
		view.NotifyChanged("Selected");
		view.ProcessFrameForTest(0.016);
		Check(view.GetElementById("row2")?.HasClass("selected") ?? false, "bind:class.selected follows a C# property");
		view.GetElementById("note").Click();
		view.ProcessFrameForTest(0.016);
		Check(model.NoteCount == 1 && model.LastEventType == "click", "a C# handler taking an HtmlEvent gets it", model.LastEventType);

		// 3. Handlers spelled the GDScript way (snake_case) find the C# methods; data paths keep their C# names.
		const string snakePage = @"
			<span id=""gold"">{{ Gold }}</span>
			<button id=""buy"" on:click=""buy"">Buy</button>
			<ul><template bind:for=""item in Items"" bind:key=""item.id"">
				<li id=""row{{ item.id }}"" on:click=""select(item.id)"">{{ item.name }}</li>
			</template></ul>";
		view = NewView(snakePage);
		model = new CsModel();
		view.Model = model;
		view.ProcessFrameForTest(0.016);
		view.GetElementById("buy").Click();
		view.ProcessFrameForTest(0.016);
		Check(model.Gold == 80, "on:click=\"buy\" (snake_case) finds the C# method Buy", model.Gold.ToString());
		view.GetElementById("row2")?.Click();
		view.ProcessFrameForTest(0.016);
		Check(model.Selected == 2, "on:click=\"select(item.id)\" (snake_case) finds the C# method Select", model.Selected.ToString());

		// 4. [Export] and the property list: what Object.get() sees.
		var exported = new ExportedModel();
		Check(exported.Get("Gold").AsInt32() == 120, "Get(\"Gold\") reads an [Export]ed property");
		Check(new CsModel().Get("Gold").VariantType == Variant.Type.Int, "Get(\"Gold\") reads a plain C# property", new CsModel().Get("Gold").VariantType.ToString());

		// 5. The view's own script as handler target and model (`model = self`), and a C# signal.
		var shop = new ShopView { Size = new Vector2(800, 600) };
		AddChild(shop);
		shop.LoadHtmlString(@"<span id=""gold"">{{ Gold }}</span>
			<ul><template bind:for=""item in Items"" bind:key=""item.id""><li id=""row{{ item.id }}"" on:click=""Select(item.id)"">{{ item.name }}</li></template></ul>
			<button id=""leave"" on:click=""LeaveNow"">Leave</button>");
		shop.Model = shop;
		shop.ProcessFrameForTest(0.016);
		int left = 0;
		shop.LeftShop += () => left++;
		Check(shop.QuerySelectorAll("li").Count == 2, "a C# HtmlView subclass as its own model", shop.QuerySelectorAll("li").Count.ToString());
		shop.GetElementById("row2")?.Click();
		shop.ProcessFrameForTest(0.016);
		Check(shop.Selected == 2, "on:click on a method of the C# HtmlView subclass", shop.Selected.ToString());
		shop.GetElementById("leave").Click();
		shop.ProcessFrameForTest(0.016);
		Check(left == 1, "a handler on the C# view emits its C# signal", left.ToString());

		// 6. A component whose script is C#: the engine's virtuals reach _Ready, and a binding calls a method of it.
		HtmlView.RegisterComponentSource("ui-bar", "<div class=\"fill\" id=\"fill\" bind:attr.data-scale=\"ScaleX()\"></div>", GD.Load<Script>("res://UiBar.cs"));
		view = NewView("<ui-bar id=\"bar\" value=\"0.5\"></ui-bar>");
		Check(UiBar.ReadyCalls == 1 && UiBar.LastValue == "0.5", "a C# HtmlComponent gets _Ready(host)", UiBar.ReadyCalls + " " + UiBar.LastValue);
		Check(view.GetElementById("fill")?.GetAttribute("data-scale") == "0.5", "a binding in a component calls a method of its C# script", view.GetElementById("fill")?.GetAttribute("data-scale") ?? "<none>");

		// 6b. Data paths are not renamed: {{ gold }} does not read a C# property Gold.
		view = NewView(@"<span id=""gold"">{{ gold }}</span>");
		view.Model = new CsModel();
		view.ProcessFrameForTest(0.016);
		Check(Text(view, "gold") != "120", "{{ gold }} does not find the C# property Gold (data paths keep their C# names)", Text(view, "gold"));

		// 7. Dictionary as a model.
		view = NewView(@"<span id=""gold"">{{ gold }}</span>");
		view.Model = new Godot.Collections.Dictionary { { "gold", 7 } };
		view.ProcessFrameForTest(0.016);
		Check(Text(view, "gold") == "7", "a Godot.Collections.Dictionary is a model", Text(view, "gold"));

		// 8. What a C# team cannot do: a plain C# object or a List<T> is not a Variant, so it cannot be assigned at all.
		string plainError = "";
		try { view.Model = Variant.From(new PlainObject()); }
		catch (Exception e) { plainError = e.GetType().Name; }
		Check(plainError != "", "a plain C# object cannot be made a Variant (it is refused)", plainError);
		string listError = "";
		try { view.Model = Variant.From(new List<int> { 1 }); }
		catch (Exception e) { listError = e.GetType().Name; }
		Check(listError != "", "a List<T> cannot be made a Variant (it is refused)", listError);

		// 9. HtmlUITester from C#.
		var tester = HtmlUITester.FromHtml("<button id=\"b\" on:click=\"Buy\">Buy</button>");
		var model2 = new CsModel();
		tester.GetView().Model = model2;
		Check(tester.Click("#b") && model2.Gold == 80, "HtmlUITester.Click runs a C# handler", model2.Gold.ToString());

		// The registry holds the component's script until it is let go: unregister before the run ends.
		HtmlView.UnregisterComponent("ui-bar");
	}

	class PlainObject { public int X = 1; }
}

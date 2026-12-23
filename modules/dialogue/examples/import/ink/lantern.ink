// An Ink story, written for the importer's tests (task 766).
VAR coins = 3
VAR lantern = "none"
CONST MAX = 5

Marra: The lantern is failing. #tired
It is cold up here.
-> keeper

=== keeper ===
Marra: Will you carry it?
* I will[.], I say. -> carry
* {coins >= 3} [Buy oil] I buy oil.
    ~ coins -= 3
    Marra: Good. {coins} coins left.
    ** [Ask for more]
        Marra: No.
    ** [Leave]
        -> DONE
+ [Not today] -> END
- (top) Marra waits.
* [Again] -> keeper
+ [Stairs] -> stairs.top
* -> END

= carry
~ lantern = "carried"
{ lantern == "carried":
    Marra: Then take it.
- else:
    Marra: Oh.
}
{ keeper > 1: Marra: Back again. | Marra: First time. }
Seen it {keeper} times, and a {red|green|blue} light.
-> stairs ->
-> DONE

=== stairs ===
= top
Up you go.
~ temp steps = 10
~ steps++
-> END

=== function is_cold(t) ===
~ return t < 3

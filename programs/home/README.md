# home: a smart home that is simulated

```console
$ home sample/evening.txt
> lamp kitchen 60
> heater bath 1500
> on kitchen
kitchen is on
> dim kitchen 50
> warm bath 22
> on bath
bath is on
> warm kitchen 22
this device cannot do that
> timer bath 30
> wait 20
> show
kitchen  on      30 W      10 Wh  lamp, 50 %
bath     on    1500 W     500 Wh  heater, room 21.0, wanted 22.0, off in 10 minutes
> wait 20
bath is off
> show
kitchen  on      30 W      20 Wh  lamp, 50 %
bath     off      0 W     625 Wh  heater, room 21.3, wanted 22.0
```

Without a file, it does what you type. [`home.h`](home.h) has the list of commands.

## How it works

[`home.c`](home.c) shows how the object features of SaferCode work together:

| Feature | What it does here |
|---|---|
| [classes](../../docs/wiki/Objects.md) | `lamp` and `heater` are devices. Name, power and energy are in `device`, once. |
| [interface](../../docs/wiki/Objects.md) | Every device can say its power and describe itself. `minute` is optional: time means nothing to a lamp. |
| [messages](../../docs/wiki/Objects.md) | `dim` is sent to any device, and only lamps know what to do with it. Nobody has to ask for the class. |
| [signal](../../docs/wiki/Objects.md) | A device tells everybody who listens that it was switched. It does not know that this is printed. |
| [component](../../docs/wiki/Objects.md) | A timer can be added to any single device, without a change to its class. |
| [counted references](../../docs/wiki/Containers.md) | `remove` lets go of the device, and everything that belongs to it is freed. |
| [units](../../docs/wiki/Money-And-Units.md) | Power times time is energy. Adding watts to hours does not compile. |

A new kind of device needs a struct, its functions and one `SC_CLASS`. Nothing else has to change,
except for the command that adds it.

## The tests

[`test.c`](test.c) runs small scripts and compares the answers. It also lets each memory allocation
fail once, including those for objects, timers and messages.

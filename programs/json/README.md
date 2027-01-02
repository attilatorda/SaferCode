# json: check, format and search JSON

```console
$ cat sample/people.json
{"people":[{"name":"Ada","born":1815,"languages":["English","French"]},
{"name":"Zo\u00eb","born":1990,"languages":[]}],"complete":true}
$ json sample/people.json
{
  "people": [
    {
      "name": "Ada",
      "born": 1815,
      "languages": [
        "English",
        "French"
      ]
    },
    {
      "name": "Zoë",
      "born": 1990,
      "languages": []
    }
  ],
  "complete": true
}
$ json sample/people.json people.1.name
Zoë
```

It says exactly where a mistake is:

```console
$ cat sample/broken.json
{
  "name": "Ada",
  "born": 1815,
}
$ json sample/broken.json
sample/broken.json:4:1: a text in quotes is expected
```

## How it works

[`json.c`](json.c) turns the text into a tree. [`json.h`](json.h) shows what a value looks like:
a list is a vector, and an object is a map that keeps the order of its names.

| Feature | What it does here |
|---|---|
| [arena](../../docs/wiki/Arenas.md) | The whole tree goes away at once. Nobody has to walk through it, and there is no leak if a mistake is found in the middle. |
| [hash map](../../docs/wiki/Containers.md) | Finds a name fast, and notices if it is there twice. |
| [vector](../../docs/wiki/Containers.md) | The values of a list. |
| [string views](../../docs/wiki/Strings.md) | Numbers point into the original text. They are never converted, so no digit gets lost. |
| [UTF-8](../../docs/wiki/Strings.md) | The text is checked first. The column of a mistake counts characters, not bytes. |

## The tests

[`test.c`](test.c) has every kind of value and every kind of mistake, with its position. Then it
changes random characters 20000 times. Whatever is still valid must be the same after writing
and reading it again.

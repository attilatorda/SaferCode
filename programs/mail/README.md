# mail: an e-mail parser

Shows an e-mail in a readable form, and saves its attachments. In the file, an e-mail looks
like this:

```console
$ cat sample/invitation.eml
From: =?utf-8?Q?Zo=C3=AB_Keller?= <zoe@example.org>
To: "Lovelace, Ada" <ada@example.org>, bob@example.org (Bob)
Cc: Friends: =?iso-8859-1?Q?Jos=E9?= <jose@example.org>;
Date: Sat, 2 Jan 2027 10:15:00 +0100
Subject: =?utf-8?B?RGlubmVyIGF0IHRoZSBjYWbDqQ==?= on
 Friday
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary="next part"

This is a message in MIME format.

--next part
Content-Type: text/plain; charset=utf-8
Content-Transfer-Encoding: quoted-printable

Hi all,

the new caf=C3=A9 opens on Friday at seven. I have reserved a table, and =
the menu is attached.

Zo=C3=AB

--next part
Content-Type: text/csv; charset=utf-8
Content-Disposition: attachment; filename="menu.csv"
Content-Transfer-Encoding: base64

ZGlzaCxwcmljZQpTb3VwLDQuNTAKUGl6emEsOS4wMApDYWtlLDMuODAK

--next part--
```

And this is what it means:

```console
$ mail sample/invitation.eml
From:    Zoë Keller <zoe@example.org>
To:      Lovelace, Ada <ada@example.org>
         Bob <bob@example.org>
Cc:      José <jose@example.org>
Date:    Sat, 2 Jan 2027 10:15:00 +0100
Subject: Dinner at the café on Friday

[1] text/plain, 106 bytes
Hi all,

the new café opens on Friday at seven. I have reserved a table, and the menu is attached.

Zoë

[2] text/csv, file menu.csv, 42 bytes
$ mail sample/invitation.eml 2 menu.csv
42 bytes saved as menu.csv
$ cat menu.csv
dish,price
Soup,4.50
Pizza,9.00
Cake,3.80
```

## How it works

[`mail.c`](mail.c) reads the headers, decodes names and subjects, and goes through the parts
of the mail. Its interface, [`mail.h`](mail.h), has one struct and one function:

```c
mail_t mail;
SC_WITH_ARENA(&arena) { rc = mail_parse(&mail, text); }
...
sc_arena_destroy(&arena);       /* all lists and texts of the mail */
```

| Feature | What it does here |
|---|---|
| [arena](../../docs/wiki/Arenas.md) | There is no `mail_free()`. The parser makes dozens of small texts and lists, and the caller removes them all with one line, also after an error. |
| [string views](../../docs/wiki/Strings.md) | Splitting and trimming copies nothing. |
| [string builder](../../docs/wiki/Strings.md) | It remembers the first error, so the decoders do not check anything. |
| [vectors](../../docs/wiki/Containers.md) | The lists of headers, people and parts. |
| [UTF-8](../../docs/wiki/Strings.md) | Old character sets become UTF-8, and broken characters are replaced. |
| [optional](../../docs/wiki/Containers.md) | `mail_header()` may find nothing. |
| [files](../../docs/wiki/Files.md) | The mail is memory-mapped. An attachment is saved completely or not at all. |

E-mails come from strangers, so the parser limits how deep parts can be nested, and the
program never prints control characters.

## The tests

[`test.c`](test.c) has examples for each rule, and for mails that are cut off. It also changes
random characters 5000 times: nothing may crash. And it lets each memory allocation fail once.

## What it does not do

It knows UTF-8, ISO-8859-1 and Windows-1252, no other character sets. File names that are split
into several pieces (RFC 2231) are not put together.

# markdown: from Markdown to HTML

````console
$ cat sample/bread.md
# Bread

This bread needs *time*, but **hardly any work**. It is from
[my grandmother](https://example.org/recipes?id=7&lang=en).

- 500 g flour
- 1/2 teaspoon yeast
- water & salt

1. Mix everything.
2. Wait until tomorrow.
3. Bake it at 240 degrees
   for 45 minutes.

> The oven must be hot.

```
if (size < 2 * before) wait();
```
$ markdown sample/bread.md
<h1>Bread</h1>
<p>This bread needs <em>time</em>, but <strong>hardly any work</strong>. It is from
<a href="https://example.org/recipes?id=7&amp;lang=en">my grandmother</a>.</p>
<ul>
<li>500 g flour</li>
<li>1/2 teaspoon yeast</li>
<li>water &amp; salt</li>
</ul>
<ol>
<li>Mix everything.</li>
<li>Wait until tomorrow.</li>
<li>Bake it at 240 degrees
   for 45 minutes.</li>
</ol>
<blockquote>The oven must be hot.</blockquote>
<pre><code>if (size &lt; 2 * before) wait();
</code></pre>
````

## How it works

There is no `malloc` in [`markdown.c`](markdown.c), and not a single check for an error. Views
point into the text. The string builder gets one piece after the other, and it remembers if
something went wrong. So there is one check, in `main()`:

```c
sc_sb_init(&sb, size);
markdown_to_html(&sb, text);
SC_String *html = sc_sb_finish(&sb);      /* NULL if memory ran out anywhere */
```

| Feature | What it does here |
|---|---|
| [string builder](../../docs/wiki/Strings.md) | See above. |
| [string views](../../docs/wiki/Strings.md) | A paragraph with many lines is one view that gets longer. |
| [checked access](../../docs/wiki/Containers.md) | The tables with the tags. |
| [files](../../docs/wiki/Files.md) | With a second name, the HTML is saved completely or not at all. |

The text may come from strangers. HTML in it is shown as text, and links such as `javascript:...`
are not made into links.

## The tests

[`test.c`](test.c) makes 20000 random texts from the characters that matter. In the result, each tag
must be closed again, in the right order. It also has texts that somebody could make to keep the
program busy for hours.

## What it does not do

It knows the common part of Markdown. There are no lists inside of lists, tables or pictures.

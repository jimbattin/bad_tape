import type { ComponentChildren } from "preact";

interface Props {
  title: ComponentChildren;
  /** Extra class on the box. */
  class?: string;
  /** The box's element id (layout.ts sectionId). */
  id?: string;
  children: ComponentChildren;
}

/** An etched group box with its title on the top edge. */
export function GroupBox({ title, class: extra, id, children }: Props) {
  return (
    <section id={id} class={extra ? `group ${extra}` : "group"}>
      <h2 class="group-title">{title}</h2>
      {children}
    </section>
  );
}

// Bun's text import (`with { type: "text" }`): a Markdown file as its text.
declare module "*.md" {
  const text: string;
  export default text;
}

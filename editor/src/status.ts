/** The progress, result or error of the last action. */
export interface Status {
  text: string;
  error: boolean;
}
export const NO_STATUS: Status = { text: "", error: false };
export const errorText = (e: unknown): string => (e instanceof Error ? e.message : String(e));
/** `n word`, with an s unless n is 1. */
export const plural = (n: number, word: string): string => `${n} ${word}${n === 1 ? "" : "s"}`;

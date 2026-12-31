// Generated from the ZX01 image descriptor table.
export interface MimeDatabase {
  addType: (arg0: string, arg1: string) => void;
  addEncoding: (arg0: string, arg1: string) => void;
  addAlias: (arg0: string, arg1: string) => void;
  read: (arg0: string) => void;
  resolve: (arg0: string) => MimeResult;
  extensions: (arg0: string) => string[];
}

export interface MimeResult {
  type: string | null;
  encoding: string | null;
}

export declare function createMimeDatabase(): MimeDatabase;

export declare function preferredMimeType(arg0: string): string | null;

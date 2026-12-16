export {
  start,
  poll,
  cancel,
  startBytes,
  pollBytes,
  readBytes,
  executeBinary
} from "./text.c";
export type {
  Header,
  BinaryRequest,
  Request,
  ExecuteBinaryRequest,
  Result,
  BinaryResult,
  BinaryExecuteResult
} from "./text.c";

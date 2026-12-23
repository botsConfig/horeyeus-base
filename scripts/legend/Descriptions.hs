-- All descriptions of the code legend, one module per part of the code base.
-- files:   path -> what the file is for.
-- symbols: path -> [(symbol as `legend missing` prints it, what it does)]. Overloads are name#2, name#3 in file order.
module Descriptions (fileDescriptions, symbolDescriptions) where

import qualified Descriptions.Ai as Ai
import qualified Descriptions.Core as Core
import qualified Descriptions.LinuxUi as LinuxUi
import qualified Descriptions.MacUi as MacUi
import qualified Descriptions.Pages as Pages
import qualified Descriptions.Passkeys as Passkeys
import qualified Descriptions.Tooling as Tooling
import qualified Descriptions.WindowsUi as WindowsUi

fileDescriptions :: [(FilePath, String)]
fileDescriptions = concat
  [LinuxUi.files, MacUi.files, WindowsUi.files, Passkeys.files, Pages.files, Core.files, Ai.files, Tooling.files]

symbolDescriptions :: [(FilePath, [(String, String)])]
symbolDescriptions = concat
  [LinuxUi.symbols, MacUi.symbols, WindowsUi.symbols, Passkeys.symbols, Pages.symbols, Core.symbols, Ai.symbols, Tooling.symbols]

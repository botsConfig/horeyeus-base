-- Code legend for the Prowseir desktop browser (by roman a. s. arco).
-- Says what every file, section, function and type is for, and where it is now.
-- Descriptions are in Descriptions/*.hs; line numbers are read from the source on every run.
-- Build with `make legend`, then run build/legend (see `usage` below).
module Main (main) where

import Control.Exception (evaluate)
import Control.Monad (filterM, forM_, unless, when)
import Data.Char (isAlphaNum, isDigit, isSpace, toLower)
import Data.List (isInfixOf, isPrefixOf, isSuffixOf, sort)
import qualified Data.Map.Strict as M
import Data.Maybe (fromMaybe, isNothing)
import System.Directory (doesDirectoryExist, doesFileExist, getCurrentDirectory, listDirectory, setCurrentDirectory)
import System.Environment (getArgs)
import System.Exit (exitFailure)
import System.FilePath (takeDirectory, takeExtension, takeFileName, (</>))
import System.IO

import Descriptions (fileDescriptions, symbolDescriptions)

usage :: String
usage = unlines
  [ "legend                   every file: P number, lines, description"
  , "legend <file>            sections of a file with line ranges (<file> = P1 or part of a path)"
  , "legend <file> <section>  functions and types of the sections whose name contains <section>; 'all' = whole file"
  , "legend find <words>      files, sections, functions and types whose name or description has every word"
  , "legend missing [file]    symbols that have no description yet"
  , "legend check             fail on missing, stale, duplicate or too long descriptions"
  ]

-- ==================== PATHS ====================

-- The same numbers as the product path table of the prowseir-desktop skill.
pathNumbers :: [(String, FilePath)]
pathNumbers = zip (map (('P' :) . show) [1 :: Int ..])
  [ "src/browser_ui.cpp", "src/browser_ui_macos.mm", "src/browser_ui_windows.cpp", "src/browser_ui.hpp"
  , "src/gtk_webkit_abi.hpp", "src/builtin_pages.hpp", "src/builtin_extra_pages.hpp", "src/config.hpp"
  , "src/updater.hpp", "src/page_style.hpp", "src/navigation.hpp", "src/js_payloads.hpp"
  , "src/extensions_manager.hpp", "tests/test_suite.cpp" ]

-- Files whose content is generated data: described as a whole, not scanned.
generatedFiles :: [FilePath]
generatedFiles = ["src/go_wasm_exec.hpp", "src/ui_i18n_data.hpp", "src/horeyeus_logo_data.hpp"]

pathLabel :: FilePath -> String
pathLabel f = fromMaybe "-" (lookup f [(p, n) | (n, p) <- pathNumbers])

isScanned :: FilePath -> Bool
isScanned f = takeExtension f `elem` [".cpp", ".hpp", ".mm"] && f `notElem` generatedFiles

listFiles :: IO [FilePath]
listFiles = do
  found <- concat <$> mapM walk ["src", "tests", "scripts"]
  let numbered = [p | (_, p) <- pathNumbers, p `elem` found]
  pure (numbered ++ [f | f <- sort found, f `notElem` numbered] ++ ["Makefile", "CMakeLists.txt"])
  where
    walk dir = do
      names <- sort <$> listDirectory dir
      let paths = map (dir </>) (filter (not . isPrefixOf ".") names)
      dirs <- filterM doesDirectoryExist paths
      nested <- mapM walk dirs
      pure (filter (`notElem` dirs) paths ++ concat nested)

-- ==================== LEXER ====================

-- Source without comments, string contents and character literals. Newlines stay, so lines still count.
data Tok = Ch !Char | Marker String

lexSource :: String -> [Tok]
lexSource = go ' ' True
  where
    -- `prev` is the previous character; `fresh` is True while only blanks were seen on this line.
    go _ _ [] = []
    go prev fresh s@(c : cs)
      | "//" `isPrefixOf` s =
          let (comment, rest) = break (== '\n') s
          in [Marker name | fresh, Just name <- [markerName comment]] ++ go ' ' False rest
      | "/*" `isPrefixOf` s = blockComment (drop 2 s)
      | c == '"' && prev == 'R' = rawString cs
      | c == '"' = Ch '"' : quoted '"' cs
      | c == '\'' && not (isDigit prev || prev `elem` "abcdefABCDEF") = quoted '\'' cs
      | c == '\n' = Ch c : go ' ' True cs
      | otherwise = Ch c : go c (fresh && isSpace c) cs
    blockComment s
      | "*/" `isPrefixOf` s = Ch ' ' : go ' ' False (drop 2 s)
    blockComment ('\n' : cs) = Ch '\n' : blockComment cs
    blockComment (_ : cs) = blockComment cs
    blockComment [] = []
    quoted q ('\\' : c : cs) = [Ch '\n' | c == '\n'] ++ quoted q cs
    quoted q (c : cs)
      | c == q = [Ch '"' | q == '"'] ++ go ' ' False cs
      | c == '\n' = Ch '\n' : go ' ' True cs
      | otherwise = quoted q cs
    quoted _ [] = []
    rawString s =
      let (delim, rest) = break (== '(') s
      in rawBody (')' : delim ++ "\"") (drop 1 rest)
    rawBody end s | end `isPrefixOf` s = Ch '"' : go ' ' False (drop (length end) s)
    rawBody end (c : cs) = [Ch '\n' | c == '\n'] ++ rawBody end cs
    rawBody _ [] = []

-- "// ==================== NAME ====================" -> NAME
markerName :: String -> Maybe String
markerName comment
  | "// ====" `isPrefixOf` comment, not (null name) = Just name
  | otherwise = Nothing
  where name = trim (dropWhileEnd' (== '=') (trim (dropWhile (== '=') (drop 3 comment))))

-- ==================== SCANNER ====================

data Kind = Function | Type | Constant deriving (Eq)

data Symbol = Symbol { symLine :: !Int, symEnd :: !Int, symKind :: Kind, symName :: String }

data Section = Section { secLine :: Int, secEnd :: Int, secInner :: Bool, secName :: String }

-- What an open brace belongs to.
data Frame
  = Scope                      -- namespace or extern "C"
  | InType Int String          -- struct or class body: symbol id, name
  | Body Int                   -- function or enum body: symbol id
  | Braces String Int Int      -- any other braces: the statement text, its line and paren depth to go back to

data Scan = Scan
  { frames :: [Frame]
  , stmt :: String             -- text since the last ; { or }, reversed
  , stmtLine :: !Int
  , parens :: !Int
  , objcClass :: Maybe (Int, String)
  , lastBody :: Maybe Int      -- function that just closed (its "body" may have been a member initialiser)
  , branches :: [([Frame], String, Int, Int)]  -- state at each open #if, restored at #else
  , symbols :: !(M.Map Int Symbol)
  , markers :: [(Int, Bool, String)]
  }

-- The last result is False when braces did not balance, so the symbols cannot be trusted.
scanSource :: String -> ([Section], [Symbol], Bool)
scanSource source = (sections, syms, null (frames final) && isNothing (objcClass final))
  where
    lineCount = length (lines source)
    final = scanLines 1 (splitLines (lexSource source)) (Scan [] "" 0 0 Nothing Nothing [] M.empty [])
    syms = numberOverloads (M.elems (symbols final))
    sections = [ Section l (sectionEnd l inner rest) inner name
               | (l, inner, name) : rest <- suffixes (reverse (markers final)) ]
    sectionEnd l inner rest =
      let next = [l' - 1 | (l', inner', _) <- rest, inner || not inner']
          enclosing = [symEnd s | inner, s <- syms, symKind s /= Constant, symLine s < l, symEnd s >= l]
      in minimum (lineCount : take 1 next ++ enclosing)

suffixes :: [a] -> [[a]]
suffixes [] = []
suffixes xs@(_ : rest) = xs : suffixes rest

splitLines :: [Tok] -> [[Tok]]
splitLines toks = case break isNewline toks of
  (l, []) -> [l]
  (l, _ : rest) -> l : splitLines rest
  where isNewline (Ch '\n') = True
        isNewline _ = False

numberOverloads :: [Symbol] -> [Symbol]
numberOverloads = go M.empty
  where
    go _ [] = []
    go seen (s : rest) =
      let n = M.findWithDefault (0 :: Int) (symName s) seen + 1
          name = if n == 1 then symName s else symName s ++ "#" ++ show n
      in s { symName = name } : go (M.insert (symName s) n seen) rest

scanLines :: Int -> [[Tok]] -> Scan -> Scan
scanLines _ [] st = st
scanLines n (l : ls) st
  | "#" `isPrefixOf` text =
      let (more, rest) = continuation text ls
      in scanLines (n + 1 + more) rest (directive (trim (drop 1 text)) st)
  | any (`isPrefixOf` text) ["@interface", "@implementation", "@protocol"], not (";" `isSuffixOf` text) =
      scanLines (n + 1) ls (foldl' (step n) (openObjc n text st) [Ch c | c <- text, c `elem` "{}"])
  | "@end" `isPrefixOf` text = scanLines (n + 1) ls (closeObjc n st)
  | otherwise = scanLines (n + 1) ls (step n (foldl' (step n) st l) (Ch ' '))
  where
    text = trim [c | Ch c <- l]
    continuation t rest
      | "\\" `isSuffixOf` t, r : rs <- rest =
          let (k, rest') = continuation (trim [c | Ch c <- r]) rs in (k + 1, rest')
      | otherwise = (0 :: Int, rest)

directive :: String -> Scan -> Scan
directive d st
  | "if" `isPrefixOf` d = st { branches = (frames st, stmt st, stmtLine st, parens st) : branches st }
  | "el" `isPrefixOf` d, (f, s, l, p) : _ <- branches st = st { frames = f, stmt = s, stmtLine = l, parens = p }
  | "endif" `isPrefixOf` d = st { branches = drop 1 (branches st) }
  | otherwise = st

openObjc :: Int -> String -> Scan -> Scan
openObjc n text st
  | "@implementation" `isPrefixOf` text =
      let (i, st') = addSymbol n Type name st in clean st' { objcClass = Just (i, name) }
  | otherwise = clean st { objcClass = Nothing }
  where
    name = takeWhile isIdent (trim (dropWhile (not . isSpace) text))
    clean s = s { stmt = "", lastBody = Nothing }

closeObjc :: Int -> Scan -> Scan
closeObjc n st = case objcClass st of
  Just (i, _) -> (endSymbol n i st) { objcClass = Nothing, stmt = "" }
  Nothing -> st { stmt = "" }

addSymbol :: Int -> Kind -> String -> Scan -> (Int, Scan)
addSymbol n kind name st = (i, st { symbols = M.insert i (Symbol n n kind name) (symbols st) })
  where i = M.size (symbols st)

endSymbol :: Int -> Int -> Scan -> Scan
endSymbol n i st = st { symbols = M.adjust (\s -> s { symEnd = n }) i (symbols st) }

step :: Int -> Scan -> Tok -> Scan
step n st (Marker name) = st { markers = (n, inBody, name) : markers st }
  where inBody = or [True | f <- frames st, isBlock f]
        isBlock (Body _) = True
        isBlock (InType _ _) = True
        isBlock _ = False
step n st (Ch c)
  | opaque = case c of
      '{' -> st { frames = Braces "" 0 0 : frames st }
      '}' -> close
      _ -> st
  | c == '{' = open
  | c == '}' = close
  | c == ';' && parens st == 0 = endStatement
  | c == ':' && trim (reverse (stmt st)) `elem` ["public", "private", "protected"] = st { stmt = "" }
  | c == '(' = push st { parens = parens st + 1 }
  | c == ')' = push st { parens = max 0 (parens st - 1) }
  | otherwise = push st
  where
    opaque = case frames st of
      Body _ : _ -> True
      Braces {} : _ -> True
      _ -> False
    push s
      | all isSpace (stmt s) = if isSpace c then s else s { stmt = [c], stmtLine = n }
      | otherwise = s { stmt = c : stmt s }
    text = trim (reverse (stmt st))
    prefix = concat [t ++ "::" | InType _ t <- reverse (frames st)]
    enter frame s = s { frames = frame : frames s, stmt = "", parens = 0, lastBody = Nothing }
    keepStatement = enter (Braces (stmt st) (stmtLine st) (parens st)) st
    open
      | parens st > 0 = keepStatement
      | null text || "," `isPrefixOf` text, Just i <- lastBody st = enter (Body i) st
      | otherwise = case classify (isNothing (objcClass st)) text of
          IsScope -> enter Scope st
          IsType opaqueBody name ->
            let (i, st') = addSymbol (stmtLine st) Type (prefix ++ name) st
            in enter (if opaqueBody then Body i else InType i name) st'
          IsFunction name ->
            let owner = maybe "" (\(_, o) -> if isMethod text then o ++ "." else "") (objcClass st)
                (i, st') = addSymbol (stmtLine st) Function (prefix ++ owner ++ name) st
            in enter (Body i) st'
          IsOther -> keepStatement
    close = case frames st of
      Scope : fs -> st { frames = fs, stmt = "", lastBody = Nothing }
      InType i _ : fs -> (endSymbol n i st) { frames = fs, stmt = "", lastBody = Nothing }
      Body i : fs -> (endSymbol n i st) { frames = fs, stmt = "", lastBody = Just i }
      Braces s l p : fs -> st { frames = fs, stmt = s, stmtLine = l, parens = p }
      [] -> st { stmt = "" }
    -- Only constants of five lines or more are listed: page text, scripts, tables.
    endStatement
      | '=' `elem` text, n - stmtLine st >= 4, not (null constant) =
          let (i, st') = addSymbol (stmtLine st) Constant (prefix ++ constant) st
          in (endSymbol n i st') { stmt = "", lastBody = Nothing }
      | otherwise = st { stmt = "", lastBody = Nothing }
    constant = lastIdent (takeWhile (`notElem` "=[") text)

-- ==================== DECLARATIONS ====================

data Decl = IsScope | IsType Bool String | IsFunction String | IsOther

-- Decides what the text in front of an opening brace declares.
classify :: Bool -> String -> Decl
classify plainCpp raw
  | not plainCpp && isMethod raw = IsFunction (selector raw)
  | ws `elem` [["extern", "\"\""], ["extern"]] || take 1 ws == ["namespace"] || take 2 ws == ["inline", "namespace"] = IsScope
  | Just name <- operatorName text = IsFunction name
  | '=' `elem` beforeParen = IsOther
  | not hasParen, key : rest <- dropWhile (`elem` ["typedef", "static", "inline", "constexpr", "const"]) ws
  , key `elem` ["struct", "class", "union", "enum"] =
      let named = filter (`notElem` ["class", "struct", "final"]) (words (takeWhile' (unwords rest)))
      in if null named then IsOther else IsType (key == "enum") (last named)
  | hasParen, name <- lastIdent beforeParen, not (null name) = IsFunction name
  | otherwise = IsOther
  where
    text = dropTemplate raw
    ws = words text
    beforeParen = takeWhile (/= '(') text
    hasParen = '(' `elem` text
    -- Up to the base class list; "::" in a name is not the start of one.
    takeWhile' (':' : ':' : cs) = ':' : ':' : takeWhile' cs
    takeWhile' (':' : _) = []
    takeWhile' (c : cs) = c : takeWhile' cs
    takeWhile' [] = []

isMethod :: String -> Bool
isMethod (c : cs) = c `elem` "-+" && "(" `isPrefixOf` trim cs
isMethod [] = False

-- "- (void)move:(int)a to:(int)b" -> "move:to:"
selector :: String -> String
selector raw = case filter (':' `elem`) parts of
  [] -> concat (take 1 parts)
  labelled -> concatMap ((++ ":") . takeWhile (/= ':')) labelled
  where
    parts = words (dropParens (0 :: Int) (drop 1 raw))
    dropParens d (c : cs)
      | c == '(' = dropParens (d + 1) cs
      | c == ')' = dropParens (d - 1) cs
      | d > 0 = dropParens d cs
      | otherwise = c : dropParens d cs
    dropParens _ [] = []

operatorName :: String -> Maybe String
operatorName text = go "" text
  where
    go before s@(c : cs)
      | "operator" `isPrefixOf` s, not (any isIdent (take 1 before)), not (any isIdent (take 1 (drop 8 s))) =
          let owner = reverse (takeWhile (\x -> isIdent x || x == ':') before)
              symbol = trim (drop 8 s)
              shown = if "()" `isPrefixOf` symbol then "()" else trim (takeWhile (/= '(') symbol)
          in Just (owner ++ "operator" ++ shown)
      | c == '(' = Nothing
      | otherwise = go (c : before) cs
    go _ [] = Nothing

dropTemplate :: String -> String
dropTemplate text
  | "template" `isPrefixOf` text = dropTemplate (trim (skip (0 :: Int) (dropWhile (/= '<') text)))
  | otherwise = text
  where
    skip d (c : cs)
      | c == '<' = skip (d + 1) cs
      | c == '>' = if d == 1 then cs else skip (d - 1) cs
      | otherwise = skip d cs
    skip _ [] = []

lastIdent :: String -> String
lastIdent s = reverse (takeWhile (\c -> isIdent c || c `elem` ":~") (dropWhile isSpace (reverse s)))

isIdent :: Char -> Bool
isIdent c = isAlphaNum c || c == '_'

trim :: String -> String
trim = dropWhileEnd' isSpace . dropWhile isSpace

dropWhileEnd' :: (a -> Bool) -> [a] -> [a]
dropWhileEnd' p = foldr (\x xs -> if null xs && p x then [] else x : xs) []

-- ==================== OUTPUT ====================

data File = File { fPath :: FilePath, fLines :: Int, fSections :: [Section], fSymbols :: [Symbol], fBalanced :: Bool }

loadFile :: FilePath -> IO File
loadFile path = do
  source <- readUtf8 path
  let (secs, syms, balanced) = if isScanned path then scanSource source else ([], [], True)
  pure (File path (length (lines source)) secs syms balanced)

readUtf8 :: FilePath -> IO String
readUtf8 path = withFile path ReadMode $ \h -> do
  hSetEncoding h =<< mkTextEncoding "UTF-8//ROUNDTRIP"
  s <- hGetContents h
  _ <- evaluate (length s)
  pure s

describe :: FilePath -> String -> String
describe path name = M.findWithDefault "(no description)" (path, name) table

table :: M.Map (FilePath, String) String
table = M.fromList [((f, s), d) | (f, entries) <- symbolDescriptions, (s, d) <- entries]

fileText :: FilePath -> String
fileText path = fromMaybe "(no description)" (lookup path fileDescriptions)

range :: Int -> Int -> String
range a b = if a == b then show a else show a ++ "-" ++ show b

showFile :: File -> String
showFile f = unwords [pathLabel (fPath f), fPath f, show (fLines f), "|", fileText (fPath f)]

showSymbol :: File -> Symbol -> String
showSymbol f s = unwords [range (symLine s) (symEnd s), symName s, "|", describe (fPath f) (symName s)]

showSection :: File -> Section -> String
showSection f s = (if secInner s then "  " else "") ++ range (secLine s) (secEnd s) ++ " " ++ secName s ++ count
  where n = length (symbolsIn f s)
        count = if n == 0 then "" else " (" ++ show n ++ ")"

symbolsIn :: File -> Section -> [Symbol]
symbolsIn f s = [x | x <- fSymbols f, symLine x >= secLine s, symLine x <= secEnd s]

lower :: String -> String
lower = map toLower

pickFile :: [FilePath] -> String -> Either String FilePath
pickFile files arg = case [p | (n, p) <- pathNumbers, lower n == lower arg] of
  p : _ -> Right p
  [] -> case [f | f <- files, f == arg || takeFileName f == arg] of
    [f] -> Right f
    _ -> case filter ((lower arg `isInfixOf`) . lower) files of
      [f] -> Right f
      [] -> Left ("no file matches " ++ arg)
      many -> Left (arg ++ " matches: " ++ unwords many)

main :: IO ()
main = do
  hSetEncoding stdout utf8
  hSetEncoding stderr utf8
  args <- getArgs
  goToRoot =<< getCurrentDirectory
  files <- listFiles
  case args of
    [] -> mapM loadCount files >>= mapM_ (putStrLn . showFile)
    [h] | h `elem` ["help", "-h", "--help"] -> putStr usage
    ["check"] -> check files
    ["missing"] -> mapM loadFile files >>= mapM_ printMissing
    ["missing", arg] -> withFileArg files arg printMissing
    "find" : ws | not (null ws) -> mapM loadFile files >>= find (concatMap words ws)
    [arg] -> withFileArg files arg overview
    arg : ws -> withFileArg files arg (section (unwords ws))
  where
    loadCount path = do
      source <- readUtf8 path
      pure (File path (length (lines source)) [] [] True)

goToRoot :: FilePath -> IO ()
goToRoot dir = do
  here <- doesFileExist (dir </> "src/browser_ui.cpp")
  if here then setCurrentDirectory dir
    else if takeDirectory dir == dir then failWith "run legend inside the browser repository"
    else goToRoot (takeDirectory dir)

failWith :: String -> IO a
failWith msg = hPutStrLn stderr ("legend: " ++ msg) >> exitFailure

withFileArg :: [FilePath] -> String -> (File -> IO ()) -> IO ()
withFileArg files arg act = either failWith (\p -> loadFile p >>= act) (pickFile files arg)

overview :: File -> IO ()
overview f = do
  putStrLn (showFile f)
  let firstSection = minimum (maxBound : map secLine (fSections f))
      before = [s | s <- fSymbols f, symLine s < firstSection]
  mapM_ (putStrLn . showSymbol f) before
  mapM_ (putStrLn . showSection f) (fSections f)

section :: String -> File -> IO ()
section wanted f
  | lower wanted == "all" = mapM_ (putStrLn . showSymbol f) (fSymbols f)
  | otherwise = do
      let hits = [s | s <- fSections f, lower wanted `isInfixOf` lower (secName s)]
      when (null hits) $ failWith ("no section of " ++ fPath f ++ " matches " ++ wanted)
      forM_ hits $ \s -> do
        putStrLn (showSection f s)
        mapM_ (putStrLn . ("  " ++) . showSymbol f) (symbolsIn f s)

find :: [String] -> [File] -> IO ()
find ws files = do
  let matches text = all ((`isInfixOf` lower text) . lower) ws
      label f = if pathLabel (fPath f) == "-" then fPath f else pathLabel (fPath f)
      hits = concat
        [ [showFile f | matches (fPath f ++ " " ++ fileText (fPath f))]
          ++ [label f ++ ":" ++ trim (showSection f s) | s <- fSections f, matches (secName s)]
          ++ [label f ++ ":" ++ showSymbol f s | s <- fSymbols f, matches (symName s ++ " " ++ describe (fPath f) (symName s))]
        | f <- files ]
      limit = 40
  when (null hits) $ failWith ("nothing matches " ++ unwords ws)
  mapM_ putStrLn (take limit hits)
  when (length hits > limit) $ putStrLn ("... " ++ show (length hits - limit) ++ " more; add a word")

missingSymbols :: File -> [Symbol]
missingSymbols f = [s | s <- fSymbols f, M.notMember (fPath f, symName s) table]

printMissing :: File -> IO ()
printMissing f = forM_ (missingSymbols f) $ \s ->
  putStrLn (fPath f ++ ":" ++ range (symLine s) (symEnd s) ++ " " ++ symName s)

check :: [FilePath] -> IO ()
check paths = do
  files <- mapM loadFile paths
  let known = M.fromList [((fPath f, symName s), ()) | f <- files, s <- fSymbols f]
      keys = [(f, s) | (f, entries) <- symbolDescriptions, (s, _) <- entries]
      problems = concat
        [ ["braces do not balance for the scanner: " ++ fPath f | f <- files, not (fBalanced f)]
        , ["no description: " ++ p | p <- paths, isNothing (lookup p fileDescriptions)]
        , ["no such file: " ++ p | (p, _) <- fileDescriptions, p `notElem` paths]
        , [ "no description: " ++ fPath f ++ ":" ++ show (symLine s) ++ " " ++ symName s | f <- files, s <- missingSymbols f]
        , ["no such code: " ++ f ++ " " ++ s | (f, s) <- keys, M.notMember (f, s) known]
        , ["described twice: " ++ unwords k | k <- duplicates ([[f, s] | (f, s) <- keys] ++ [[f] | (f, _) <- fileDescriptions])]
        , ["over " ++ show maxLength ++ " characters: " ++ f ++ " " ++ s | (f, s, d) <- allEntries, length d > maxLength]
        , ["empty: " ++ f ++ " " ++ s | (f, s, d) <- allEntries, null (trim d)]
        ]
      allEntries = [(f, "", d) | (f, d) <- fileDescriptions] ++ [(f, s, d) | (f, es) <- symbolDescriptions, (s, d) <- es]
  mapM_ putStrLn problems
  unless (null problems) $ failWith (show (length problems) ++ " problems")
  putStrLn (unwords ["legend OK:", show (length paths), "files,", show (M.size known), "symbols"])
  where maxLength = 100

duplicates :: Ord a => [a] -> [a]
duplicates xs = M.keys (M.filter (> (1 :: Int)) (M.fromListWith (+) [(x, 1) | x <- xs]))

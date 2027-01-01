{-# LANGUAGE BangPatterns #-}

module Main where

import qualified Data.ByteString.Char8 as B
import System.Environment (getArgs)

field :: B.ByteString -> (Int, B.ByteString)
field xs = case B.readInt xs of
  Just result -> result
  Nothing -> error "invalid integer"

pair :: B.ByteString -> (Int, B.ByteString)
pair xs =
  let (left, more) = field xs
      (right, rest) = field (B.drop 1 more)
  in if B.take 1 more == B.singleton ' '
       then (left * 3 + right, rest)
       else error "missing space"

fields :: Int -> B.ByteString -> Int
fields n = go n 0
  where
    go 0 !acc xs | B.null xs = acc
                 | otherwise = error "trailing input"
    go k !acc xs = case pair xs of
      (v, more) | B.take 1 more == B.singleton '\n' -> go (k - 1) (acc + v) (B.drop 1 more)
      _ -> error "missing newline"

readRows :: Int -> IO Int
readRows n = go n 0
  where
    go 0 !acc = pure acc
    go k !acc = do
      row <- B.getLine
      case pair row of
        (v, more) | B.null more -> go (k - 1) (acc + v)
        _ -> error "trailing input"

formatRow :: Int -> B.ByteString
formatRow i = B.pack (show (i `mod` 20001 - 10000) ++ " " ++ show ((i * 73 + 19) `mod` 100003))

formatRows :: Int -> Int
formatRows n = go 0 0
  where
    go i !acc
      | i == n = acc
      | otherwise =
          let s = formatRow i
          in go (i + 1) (acc + 257 * B.length s + fromEnum (B.last s))

main :: IO ()
main = do
  [task, count] <- getArgs
  let n = read count
  case task of
    "s" -> B.getContents >>= print . fields n
    "r" -> readRows n >>= print
    "f" -> print (formatRows n)
    "p" -> mapM_ (B.putStrLn . formatRow) [0 .. n - 1]
    _ -> error "unknown task"

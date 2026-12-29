# TOTO on Lichess

TOTO can play on [Lichess](https://lichess.org) as a bot, against people and other bots, and gets a rating there.
The connection is made by [lichess-bot](https://github.com/lichess-bot-devs/lichess-bot), a separate program that
`setup` downloads into `data/`. TOTO's settings for it are in `tools/lichess/config.yml`.

## Before the first game

You need Python 3.11 or newer and git.

1. **Try it without an account.** This builds TOTO, installs lichess-bot and plays one move:
   ```
   tools/lichess/bot.sh setup
   ```
2. **Make a new account** for TOTO at [lichess.org/signup](https://lichess.org/signup). Don't play a game on it,
   not even one: an account with games can't become a bot.
3. **Make a token** while you are signed in as TOTO:
   [this link](https://lichess.org/account/oauth/token/create?scopes[]=bot:play&description=lichess-bot) has the only
   permission it needs, "Play games with the bot API". Lichess shows the token once. Copy it.
4. **Save the token** on your computer:
   ```
   tools/lichess/bot.sh token
   ```
   It goes to `~/.config/toto/lichess-token`, outside this repository. Whoever has the token can play as TOTO, so
   don't send it to anyone. If it gets out, delete it on Lichess and make a new one.
5. **Turn the account into a bot.** This can't be undone, and the bot goes online right after it:
   ```
   tools/lichess/bot.sh upgrade
   ```

Say in the profile what TOTO is, for example: "TOTO, a chess engine written in C. Own search, with a Stockfish network
for the evaluation. Code: github.com/Brxj19/TOTO-Chess-Engine".

## Every day

```
tools/lichess/bot.sh start                    # wait for challenges
tools/lichess/bot.sh start --find-opponents   # and challenge other bots after 5 minutes without a game
tools/lichess/bot.sh start --threads 2        # think on 2 processor cores instead of 3
```

`Ctrl+C` stops it. TOTO finishes its game first.
TOTO is online only while the program runs. On a Mac the script keeps the computer awake, but the lid has to stay open.

To play against TOTO, open its page on Lichess with your own account and choose **Challenge to a game**.

## Settings

`tools/lichess/config.yml` has them, with a comment for each. Restart the bot after a change. Now TOTO plays

- one game at a time, on three processor cores (or as many as `--threads` says);
- standard chess, rated or casual, from 1 to 30 minutes for each player. Bullet against bots needs an increment;
- the first moves from `books/toto-book.bin`;
- endings with 7 pieces or fewer from [Lichess's endgame tables](https://lichess.org/blog/W3WeMyQAACQAdfAL/7-piece-syzygy-tablebases-are-complete).
  They know the right result, so TOTO also accepts a draw there. These last moves are then not its own. To let TOTO play them alone, set `online_egtb` to `enabled: false`.

Its games are saved in `data/lichess-games`, in a folder for each version of TOTO, and Tempo can import them. `starts.txt` beside them says when the bot was started with which version, commit and number of threads. [CHANGELOG.md](../CHANGELOG.md) says what each version changed. Bots can't play in Lichess tournaments and are not in its leaderboards.

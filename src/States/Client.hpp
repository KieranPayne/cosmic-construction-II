#pragma once
#include "../Core/PCH.hpp"
#include "../Gameplay/World/Planet.hpp"
#include "../Core/State.hpp"
#include "../Gameplay/Entities/PlayerData.hpp"
#include "../Input/InputBundle.hpp"
#include "../Gameplay/World/World.hpp"
#include "../Behaviour/Knowledge/KnowledgeGraph.hpp"
#include "../Behaviour/Knowledge/KnowledgeDatabase.hpp"
#include "../Behaviour/Flowchart/FlowchartEditor.hpp"
namespace cc
{
    /**
     * @brief The game state in which the player plays: connects to a Server over TCP, mirrors the part
     *        of the world it has received, draws it, and sends the player's actions back.
     *
     * The client works the same whether the server is on another machine or in this program.
     * Packets are received without blocking each frame, and outgoing packets are queued and sent
     * without blocking. Nothing is drawn until the server's join data has arrived.
     *
     * Uses `renderTarget`, `inputState` and `deltaTime`, which come from the Kosmic::State base class.
     */
    class Client : public Kosmic::State
    {
    public:
        PlayerData prevPlayerData;
        // packets received before join data is received
        std::vector<sf::Packet> packetBuffer;
        std::vector<double> timesBetweenTicks;
        sf::Clock tickTimer;
        uint64_t serverTickCounter = 0;
        std::unique_ptr<World> world;
        int playerIndex;

        /// Set by LogMessage() so that the chat window scrolls to the newest message the next time it is drawn.
        bool chatLogScrollToBottom = false;

        /// True while the pause menu is showing. While paused the world is not updated and no chunk requests
        /// or player data are sent, but incoming packets are still processed.
        bool paused = false;

        /// True while the connection to the server is open.
        bool connected = false;

        /// True once the server's JOIN_DATA packet has been processed. Updating and drawing wait for this.
        bool loadedJoinData = false;

        /// Connection to the server. Non-blocking after ConnectToServer() succeeds.
        sf::TcpSocket socket;

        /// Chat and server messages shown in the chat window, oldest first.
        std::vector<std::string> chatLog = {};

        /// Packets waiting to be sent to the server, oldest first. FlushOutgoing() sends them and retries
        /// the front packet if it was only partly sent.
        std::deque<sf::Packet> outgoingPackets;

        /// Index into `planets` of the planet the player is on. Set from the server's data when joining.
        int activePlanet = 0;

        /// @brief Draws the full-screen pause menu: resume, plus "save and quit" for the host or "disconnect" for other players.
        void DisplayPauseMenu();

    public:
        void OnKnowledgeDatabaseUpdated();
        void Tick();
        /**
         * @brief Sends the current input bundle. note that if for example the tick label is tick 0, these are the inputs leading up to the
         *        tick counter rolling over to 1.
         *
         *
         */
        void SendInputBundle();

        /**
         * @brief Per-frame update. Receives and sends network packets, then, once connected and joined,
         *        handles the pause toggle, updates the active planet, requests chunks that are in view
         *        but missing, draws the chat window, and periodically sends this player's data.
         *
         * Also has a debug shortcut: pressing I places a test image made of tiles.
         */
        void DerivedUpdate();

        /// @brief Per-frame drawing: the active planet as seen by its camera, then the other players' view
        ///        rectangles. Draws nothing until connected and join data has loaded.
        void DerivedRender();

        /**
         * @brief Creates the client with one empty planet. Does not connect; see ConnectToServer().
         * @param target The render target to draw to.
         */
        Client(sf::RenderTarget *target);

        /**
         * @brief Connects to a server and sends this player's username.
         *
         * Blocks until the connection succeeds or fails; afterwards the socket is non-blocking.
         * @param ip The server's address.
         * @param port The server's TCP port.
         * @return true if connected (or already connected), false if the connection failed.
         */
        bool ConnectToServer(sf::IpAddress &ip, unsigned short port);

        /**
         * @brief Queues a packet to be sent to the server. It is actually sent by FlushOutgoing().
         * @param packet The packet to send. It is copied. Silently dropped if not connected.
         */
        void SendPacket(sf::Packet &packet);

    private:
        // ---- networking ----

        /**
         * @brief Handles one packet from the server, dispatching on its message type.
         *
         * Handled: JOIN_DATA, PLAYER_JOINED, PLAYER_LEFT, SERVER_MESSAGE, CHAT_MESSAGE, CHUNK_DATA,
         * SET_TILES, ADD_ENTITIES, UPDATE_ENTITIES and UPDATE_PLAYER_DATA. Other types are ignored.
         * @param packet The received packet, positioned at its start.
         */
        void ProcessPacket(sf::Packet &packet);

        /**
         * @brief Handles the server's join data: the list of players (this client's own saved camera is
         *        applied), the chunks around the player, and all entities on the planet.
         * @param packet The JOIN_DATA packet, positioned just after the message type.
         */
        void LoadJoinData(sf::Packet &packet);

        /**
         * @brief Handles another player joining: adds them to the other players and logs it.
         * @param packet The PLAYER_JOINED packet, positioned just after the message type.
         */
        void NewPlayerJoined(sf::Packet &packet);

        /// @brief Adds a player to `otherPlayers`, `prevOtherPlayers` and `prevOtherClocks` together so they stay parallel.
        void AddPlayer(const PlayerData &player);

        /// @brief Removes the first other player with this username from all three parallel lists. Does nothing if not found.
        void RemoveOtherPlayer(const std::string &username);

        /// @brief Whether the connection to the server is open.
        bool IsConnected()
        {
            return connected;
        }

        /// @brief Marks the connection as closed and returns to the main menu. Replaces the current state,
        ///        which destroys this client, so nothing may use it afterwards.
        void OnServerClosed();

        /// @brief Reads and handles every packet currently waiting from the server, and handles disconnection.
        void ReceivePackets();

        /// @brief Sends this player's username, which tells the server to send the join data.
        void SendUsername();

        /// @brief Sends queued packets in order, stopping at the first one that cannot be fully sent
        ///        and retrying it next time. Returns to the main menu if the server disconnected.
        void FlushOutgoing();

        void ProcessTickBroadcast(sf::Packet &p);

    public:
        std::unordered_map<uint64_t, std::vector<InputBundle>> queuedInputs;

        InputBundle currInputBundle;

        /// Text typed so far into the chat input box (up to 255 characters).
        char chatInput[256] = "";

        /**
         * @brief Adds a line to the chat log and scrolls to it.
         * @param message The text.
         * @param origin Where it came from, which sets the prefix.
         * @param username The sender's name. Only used when `origin` is PLAYER.
         */
        void LogMessage(std::string message, ChatMessageOrigin origin, std::string username = "");

    private:
        // ---- chat and drawing ----

        /// @brief Logs a chat message locally and sends it to the server.
        void SendChatMessage(const std::string &text);

        /// @brief Draws the chat window: the message log and the input box with a Send button.
        void DrawLogWindow();

        /// @brief Draws an outline of each other player's visible area on the active planet, in a colour based
        ///        on their username, interpolating between their last two updates.
        void DrawOtherPlayers();

        /// @brief Returns this client's current player data (username, camera position and zoom, planet and
        ///        window size) for sending to the server.
        PlayerData GetPlayerData();

        // --- UNDOCUMENTED STUFF ---
        std::unique_ptr<KnowledgeGraph> knowledgeGraph;
        bool showingKnowledgeGraph = false;
        std::unique_ptr<FlowchartEditor> flowchartEditor;
        bool showingFlowchartEditor = false;
        double simAccumulator = 0.0;
        bool bufferingTicks = true;
        float renderAlpha = 1.0f;

        void StepSimulationTick();
    };
}
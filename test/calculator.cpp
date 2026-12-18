/*
 * Yutovo Solver
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <memory>
#include <thread>
#include <clocale>
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>
#include "types.h"
#include "mock.h"

namespace yutovo_test
{

//The real parser does not know simplify, the symbolic parser parses it as its own function and reports a wrong arguments count
TEST_F(SolverTest, auto_simplify_shows_symbolic_parser_error)
{
    auto request = MakeAutoRequest("simplify()");
    rapidjson::Document reply;
    solver->Solve(request, reply);

    ASSERT_TRUE(reply.HasMember("error")) << "Expected a parser error reply";
    const auto& error = reply["error"];
    ASSERT_EQ(error["error_code"].GetInt(), static_cast<int>(ErrorCode::PARSER_ERROR));
    ASSERT_EQ(error["parser_error_code"].GetInt(), static_cast<int>(ParserExceptionCode::WrongArgumentsCount));
    ASSERT_EQ(error["pos"].GetInt(), 0);
}

//sin is a real parser function, so the wrong arguments count error comes from the real parser
TEST_F(SolverTest, auto_wrong_arguments_count_keeps_real_parser_error)
{
    auto request = MakeAutoRequest("sin(1,2)");
    rapidjson::Document reply;
    solver->Solve(request, reply);

    ASSERT_TRUE(reply.HasMember("error")) << "Expected a parser error reply";
    const auto& error = reply["error"];
    ASSERT_EQ(error["error_code"].GetInt(), static_cast<int>(ErrorCode::PARSER_ERROR));
    ASSERT_EQ(error["parser_error_code"].GetInt(), static_cast<int>(ParserExceptionCode::WrongArgumentsCount));
    ASSERT_TRUE(error["pos"].GetInt() == 0);
}

//The real parser parses the operator and stops at the missing operand
TEST_F(SolverTest, auto_incomplete_expression_keeps_real_parser_error)
{
    auto request = MakeAutoRequest("1 +");
    rapidjson::Document reply;
    solver->Solve(request, reply);

    ASSERT_TRUE(reply.HasMember("error")) << "Expected a parser error reply";
    const auto& error = reply["error"];
    ASSERT_EQ(error["error_code"].GetInt(), static_cast<int>(ErrorCode::PARSER_ERROR));
    ASSERT_TRUE(error["pos"].GetInt() == 3);
}

//foo is unknown for both parsers, the real parser is tried first and its error is kept
TEST_F(SolverTest, auto_unknown_function_keeps_real_parser_error)
{
    auto request = MakeAutoRequest("foo(1+2)");
    rapidjson::Document reply;
    solver->Solve(request, reply);

    ASSERT_TRUE(reply.HasMember("error")) << "Expected a parser error reply";
    const auto& error = reply["error"];
    ASSERT_EQ(error["error_code"].GetInt(), static_cast<int>(ErrorCode::PARSER_ERROR));
    ASSERT_EQ(error["parser_error_code"].GetInt(), static_cast<int>(ParserExceptionCode::UnknownIdentifier));
    ASSERT_EQ(error["pos"].GetInt(), 0);
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, auto_symbolic_expand_after_evalf_error)
{
    setlocale(LC_ALL, "");
    std::vector<std::string> expressions =
        {
            "x+2*x+pow(x,2)+3*x+55",
            "evalf(y+3.4*y)",
            "evalf(sqrt(y)+y+3.4*y)",
            "expand(pow(pow(x,3)+x+3,2))",
            "simplify(1-pow(cos(x),2))",
            "simplify(pow(x+y,2)-pow(x,2)-2*x*y)",
            "simplify(pow(x+y,2)+pow(x+y,2))",
            "simplify(x)",
            "simplify(x)"
        };

    for (const auto& expr : expressions)
    {
        auto request = MakeAutoRequest(expr.c_str());
        auto& alloc = request.GetAllocator();
        rapidjson::Value order(rapidjson::kArrayType);
        for (int t : {1,2,3,4,6,7,8,9})
            order.PushBack(t, alloc);
        request.AddMember("results_order", order, alloc);
        rapidjson::Document reply;
        solver->Solve(request, reply);
    }

    {
        auto request = MakeRequest(ResultType::SYMBOLIC_REAL, "expand(pow(pow(x,3)+x+3,2))");
        rapidjson::Document reply;
        solver->Solve(request, reply);
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        reply.Accept(writer);
        ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
        ASSERT_TRUE(reply.HasMember("result_type"));
        ASSERT_EQ(reply["result_type"].GetInt(), static_cast<int>(ResultType::SYMBOLIC_REAL));
    }
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, thread_auto_symbolic_expand_after_evalf_error)
{
    std::thread t(
        [this]
        {
            for (int i = 0; i < 10; ++i)
            {
                {
                    auto request = MakeAutoRequest("evalf(sqrt((y)/(2))+y+3.4*y)");
                    rapidjson::Document reply;
                    solver->Solve(request, reply);
                }

                {
                    auto request = MakeAutoRequest("expand(pow(pow(x,3)+x+3,2))");
                    rapidjson::Document reply;
                    solver->Solve(request, reply);
                    rapidjson::StringBuffer buffer;
                    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
                    reply.Accept(writer);
                    ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
                    ASSERT_TRUE(reply.HasMember("result_type"));
                }
            }
        });
    t.join();
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, two_solvers_concurrent)
{
    auto solver2 = MakeSolver("solver_guid-2");
    {
        rapidjson::Document request, reply;
        request.SetObject();
        solver2->Solve(request, reply);
    }

    std::thread t1(
        [this]
        {
            for (int i = 0; i < 20; ++i)
            {
                auto request = MakeAutoRequest("evalf(sqrt((y)/(2))+y+3.4*y)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
            }
        });

    std::thread t2(
        [&solver2]
        {
            for (int i = 0; i < 20; ++i)
            {
                rapidjson::Document request, reply;
                request.SetObject();
                auto& alloc = request.GetAllocator();
                request.AddMember("result_type", static_cast<int>(ResultType::AUTO), alloc);
                std::string expr = "expand((x^3+x+3)^2);";
                request.AddMember("expression", rapidjson::Value(expr.c_str(), alloc), alloc);
                request.AddMember("id", rapidjson::Value(rapidjson::kArrayType).Move(), alloc);
                request.AddMember("timestamp", 1, alloc);
                solver2->Solve(request, reply);
            }
        });

    t1.join();
    t2.join();
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, one_solver_concurrent)
{
    std::thread t1(
        [this]
        {
            for (int i = 0; i < 20; ++i)
            {
                auto request = MakeAutoRequest("evalf(sqrt((y)/(2))+y+3.4*y)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
            }
        });

    std::thread t2(
        [this]
        {
            for (int i = 0; i < 20; ++i)
            {
                auto request = MakeAutoRequest("expand((x^3+x+3)^2)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
            }
        });

    t1.join();
    t2.join();
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, row0_repro)
{
    for (int i = 0; i < 10; ++i)
    {
        auto request = MakeAutoRequest("x+2*x+pow(x,2)+3*pow(x,55)");
        rapidjson::Document reply;
        solver->Solve(request, reply);
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        reply.Accept(writer);
        ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
    }
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, row0_semicolon_repro)
{
    for (int i = 0; i < 10; ++i)
    {
        auto request = MakeAutoRequest("x+2*x+pow(x,2)+3*pow(x,55);");
        rapidjson::Document reply;
        solver->Solve(request, reply);
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        reply.Accept(writer);
        ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
    }
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, row0_concurrent_with_evalf_error)
{
    std::thread t1(
        [this]
        {
            for (int i = 0; i < 20; ++i)
            {
                auto request = MakeAutoRequest("evalf(sqrt((y)/(2))+y+3.4*y)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
            }
        });

    std::thread t2(
        [this]
        {
            for (int i = 0; i < 20; ++i)
            {
                auto request = MakeAutoRequest("x+2*x+pow(x,2)+3*pow(x,55)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
                rapidjson::StringBuffer buffer;
                rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
                reply.Accept(writer);
                ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
            }
        });

    t1.join();
    t2.join();
}

//Helper test for the CodeTest.Code53 test in yutovo-editor
TEST_F(SolverTest, multiple_solvers_same_exports)
{
    std::vector<std::unique_ptr<CalculatorSolver>> solvers;
    for (int i = 0; i < 5; ++i)
    {
        auto s = MakeSolver(std::string("solver_guid-") + std::to_string(i));
        rapidjson::Document request, reply;
        request.SetObject();
        s->Solve(request, reply);
        solvers.push_back(std::move(s));
    }

    std::vector<std::string> expressions =
        {
            "x+2*x+pow(x,2)+3*x+55",
            "evalf(y+3.4*y)",
            "evalf(sqrt(y)+y+3.4*y)",
            "expand(pow(pow(x,3)+x+3,2))",
            "simplify(1-pow(cos(x),2))",
            "simplify(pow(x+y,2)-pow(x,2)-2*x*y)",
            "simplify(pow(x+y,2)+pow(x+y,2))",
            "simplify(x)",
            "simplify(x)"
        };

    for (size_t i = 0; i < expressions.size(); ++i)
    {
        auto request = MakeAutoRequest(expressions[i].c_str());
        rapidjson::Document reply;
        solvers[i % solvers.size()]->Solve(request, reply);
    }
}

//A definition solved with include_document must be visible to another solver of the document through the shared exports
TEST_F(SolverTest, shared_exports_visible_across_solvers)
{
    auto solver2 = MakeSolver("solver_guid-2");
    {
        rapidjson::Document request, reply;
        request.SetObject();
        solver2->Solve(request, reply);
    }

    auto definition = MakeRequest(ResultType::REAL, "a=5");
    definition.AddMember("include_document", true, definition.GetAllocator());
    rapidjson::Document definition_reply;
    solver->Solve(definition, definition_reply);
    ASSERT_FALSE(definition_reply.HasMember("error")) << "Unexpected solver error";
    ASSERT_TRUE(definition_reply.HasMember("result_type"));
    ASSERT_EQ(definition_reply["result_type"].GetInt(), static_cast<int>(ResultType::NONE));

    auto request = MakeRequest(ResultType::REAL, "a*2");
    rapidjson::Document reply;
    solver2->Solve(request, reply);
    ASSERT_FALSE(reply.HasMember("error")) << "Unexpected solver error";
    ASSERT_TRUE(reply.HasMember("result_type"));
    ASSERT_EQ(reply["result_type"].GetInt(), static_cast<int>(ResultType::REAL));
}

TEST_F(SolverTest, pending_break_cancels_next_solve)
{
    rapidjson::Document break_request;
    break_request.SetObject();
    auto& alloc = break_request.GetAllocator();
    rapidjson::Value id(rapidjson::kArrayType);
    id.PushBack(1, alloc);
    break_request.AddMember("id", id, alloc);
    break_request.AddMember("timestamp", 1, alloc);

    rapidjson::Document break_reply;
    solver->BreakSolving(break_request, break_reply);
    ASSERT_FALSE(break_reply.HasMember("error"));

    auto request = MakeRequest(ResultType::REAL, "1+2");
    request.RemoveMember("id");
    rapidjson::Value rid(rapidjson::kArrayType);
    rid.PushBack(1, request.GetAllocator());
    request.AddMember("id", rid, request.GetAllocator());

    rapidjson::Document reply;
    solver->Solve(request, reply);
    ASSERT_TRUE(reply.HasMember("error"));
    ASSERT_EQ(reply["error"]["error_code"].GetInt(), static_cast<int>(ErrorCode::PARSER_ERROR));
    ASSERT_EQ(reply["error"]["parser_error_code"].GetInt(), static_cast<int>(ParserExceptionCode::Break));
}

TEST_F(SolverTest, break_solving_race_condition)
{
    std::atomic<bool> stop{false};
    std::atomic<int> solves{0};

    std::thread worker(
        [this, &stop, &solves]
        {
            while (!stop.load())
            {
                auto request = MakeAutoRequest("expand((x+1)^30)");
                rapidjson::Document reply;
                solver->Solve(request, reply);
                ++solves;
            }
        });

    for (int i = 0; i < 200; ++i)
    {
        rapidjson::Document request, reply;
        request.SetObject();
        auto& alloc = request.GetAllocator();
        request.AddMember("id", rapidjson::Value(rapidjson::kArrayType).Move(), alloc);
        request.AddMember("timestamp", 1, alloc);
        solver->BreakSolving(request, reply);
        std::this_thread::yield();
    }

    stop.store(true);
    worker.join();
    ASSERT_GT(solves.load(), 0);
}


//German locale: the German word identifiers of the unit systems must resolve
TEST_F(SolverTest, german_units_solve)
{
    auto german_solver = MakeSolver("solver_german");
    rapidjson::Document locale_request, locale_reply;
    locale_request.SetObject();
    locale_reply.SetObject();
    locale_request.AddMember("language", (int)Language::German, locale_request.GetAllocator());
    german_solver->SetLocale(locale_request, locale_reply);
    ASSERT_FALSE(locale_reply.HasMember("error")) << "SetLocale(German) failed";

    //the first solve after SetLocale answers SOLVER_RESTARTED (a restart handshake), retry once
    auto solve = [&german_solver](const char* expression) -> rapidjson::Document
        {
            auto request = MakeAutoRequest(expression);
            rapidjson::Document reply;
            reply.SetObject();
            german_solver->Solve(request, reply);
            if (reply.HasMember("error") && reply["error"].IsObject() &&
                reply["error"].HasMember("error_code") &&
                reply["error"]["error_code"].GetInt() == (int)ErrorCode::SOLVER_RESTARTED_ERROR)
            {
                reply.SetObject();
                german_solver->Solve(request, reply);
            }
            return reply;
        };

    auto reply = solve("1km");
    ASSERT_FALSE(reply.HasMember("error")) << "1km failed under the German locale";

    reply = solve("1zoll{us}");
    ASSERT_FALSE(reply.HasMember("error")) << "1zoll{us} failed under the German locale";

    reply = solve("1werst{rus}");
    ASSERT_FALSE(reply.HasMember("error")) << "1werst{rus} failed under the German locale";

    reply = solve("2jahr");
    ASSERT_FALSE(reply.HasMember("error")) << "2jahr failed under the German locale";

    reply = solve("1€*2");
    ASSERT_FALSE(reply.HasMember("error")) << "currency under German failed";
}

//French locale: the French word identifiers of the unit systems must resolve
TEST_F(SolverTest, french_units_solve)
{
    auto french_solver = MakeSolver("solver_french");
    rapidjson::Document locale_request, locale_reply;
    locale_request.SetObject();
    locale_reply.SetObject();
    locale_request.AddMember("language", (int)Language::French, locale_request.GetAllocator());
    french_solver->SetLocale(locale_request, locale_reply);
    ASSERT_FALSE(locale_reply.HasMember("error")) << "SetLocale(French) failed";

    //the first solve after SetLocale answers SOLVER_RESTARTED (a restart handshake), retry once
    auto solve = [&french_solver](const char* expression) -> rapidjson::Document
        {
            auto request = MakeAutoRequest(expression);
            rapidjson::Document reply;
            reply.SetObject();
            french_solver->Solve(request, reply);
            if (reply.HasMember("error") && reply["error"].IsObject() &&
                reply["error"].HasMember("error_code") &&
                reply["error"]["error_code"].GetInt() == (int)ErrorCode::SOLVER_RESTARTED_ERROR)
            {
                reply.SetObject();
                french_solver->Solve(request, reply);
            }
            return reply;
        };

    auto reply = solve("1km");
    ASSERT_FALSE(reply.HasMember("error")) << "1km failed under the French locale";

    reply = solve("1pouce{us}");
    ASSERT_FALSE(reply.HasMember("error")) << "1pouce{us} failed under the French locale";

    reply = solve("1verste{rus}");
    ASSERT_FALSE(reply.HasMember("error")) << "1verste{rus} failed under the French locale";

    reply = solve("2an");
    ASSERT_FALSE(reply.HasMember("error")) << "2an failed under the French locale";

    reply = solve("1€*2");
    ASSERT_FALSE(reply.HasMember("error")) << "currency under French failed";
}

//Italian locale: the Italian word identifiers of the unit systems must resolve
TEST_F(SolverTest, dutch_units_solve)
{
    auto dutch_solver = MakeSolver("solver_dutch");
    rapidjson::Document locale_request, locale_reply;
    locale_request.SetObject();
    locale_reply.SetObject();
    locale_request.AddMember("language", (int)Language::Dutch, locale_request.GetAllocator());
    dutch_solver->SetLocale(locale_request, locale_reply);
    ASSERT_FALSE(locale_reply.HasMember("error")) << "SetLocale(Dutch) failed";

    //the first solve after SetLocale answers SOLVER_RESTARTED (a restart handshake), retry once
    auto solve = 
        [&dutch_solver](const char* expression) -> rapidjson::Document
        {
            auto request = MakeAutoRequest(expression);
            rapidjson::Document reply;
            reply.SetObject();
            dutch_solver->Solve(request, reply);
            if (reply.HasMember("error") && reply["error"].IsObject() &&
                reply["error"].HasMember("error_code") &&
                reply["error"]["error_code"].GetInt() == (int)ErrorCode::SOLVER_RESTARTED_ERROR)
            {
                reply.SetObject();
                dutch_solver->Solve(request, reply);
            }
            return reply;
        };

    auto reply = solve("1km");
    ASSERT_FALSE(reply.HasMember("error")) << "1km failed under the Dutch locale";

    reply = solve("1duim{us}");
    ASSERT_FALSE(reply.HasMember("error")) << "1duim{us} failed under the Dutch locale";

    reply = solve("1werst{rus}");
    ASSERT_FALSE(reply.HasMember("error")) << "1werst{rus} failed under the Dutch locale";

    reply = solve("2jaar");
    ASSERT_FALSE(reply.HasMember("error")) << "2jaar failed under the Dutch locale";

    reply = solve("1€*2");
    ASSERT_FALSE(reply.HasMember("error")) << "currency under Dutch failed";
}

TEST_F(SolverTest, italian_units_solve)
{
    auto italian_solver = MakeSolver("solver_italian");
    rapidjson::Document locale_request, locale_reply;
    locale_request.SetObject();
    locale_reply.SetObject();
    locale_request.AddMember("language", (int)Language::Italian, locale_request.GetAllocator());
    italian_solver->SetLocale(locale_request, locale_reply);
    ASSERT_FALSE(locale_reply.HasMember("error")) << "SetLocale(Italian) failed";

    //the first solve after SetLocale answers SOLVER_RESTARTED (a restart handshake), retry once
    auto solve = [&italian_solver](const char* expression) -> rapidjson::Document
        {
            auto request = MakeAutoRequest(expression);
            rapidjson::Document reply;
            reply.SetObject();
            italian_solver->Solve(request, reply);
            if (reply.HasMember("error") && reply["error"].IsObject() &&
                reply["error"].HasMember("error_code") &&
                reply["error"]["error_code"].GetInt() == (int)ErrorCode::SOLVER_RESTARTED_ERROR)
            {
                reply.SetObject();
                italian_solver->Solve(request, reply);
            }
            return reply;
        };

    auto reply = solve("1km");
    ASSERT_FALSE(reply.HasMember("error")) << "1km failed under the Italian locale";

    reply = solve("1pollice{us}");
    ASSERT_FALSE(reply.HasMember("error")) << "1pollice{us} failed under the Italian locale";

    reply = solve("1versta{rus}");
    ASSERT_FALSE(reply.HasMember("error")) << "1versta{rus} failed under the Italian locale";

    reply = solve("2anno");
    ASSERT_FALSE(reply.HasMember("error")) << "2anno failed under the Italian locale";

    reply = solve("1€*2");
    ASSERT_FALSE(reply.HasMember("error")) << "currency under Italian failed";
}

}
